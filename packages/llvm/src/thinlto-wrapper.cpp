/* C API wrapper around the ThinLTO code generator of LLVM (llvm/LTO/legacy/ThinLTOCodeGenerator.h).
 *
 * The LLVM C API has no ThinLTO: the pass pipelines of its textual pass builder cannot import functions across modules, because
 * the import needs the combined summary index of all modules. The ThinLTO code generator, which is part of libLLVMLTO and has no C
 * API (the one of llvm-c/lto.h lives in the shared libLTO only), does all steps of ThinLTO in process: it builds the combined index,
 * promotes and internalizes symbols, imports functions into the modules, optimizes them with the post-link pipeline and emits one
 * object per module, with the modules processed on a thread pool. These functions expose it in the style of the LLVM C API: they
 * take the LLVM C handles, return true on failure and hand out error messages, that have to be released with LLVMDisposeMessage.
 *
 * The flow of a ThinLTO build:
 *   1. Per module: run the `thinlto-pre-link<Ox>` pipeline, then SpiceThinLTOWriteBitcode. Both can run in parallel for different
 *      modules, if each module has its own context.
 *   2. SpiceThinLTOCreate, SpiceThinLTOAddModule for every module (in a fixed order), SpiceThinLTOPreserveSymbol for the symbols
 *      that the code outside of the modules references.
 *   3. SpiceThinLTORun, then SpiceThinLTOGetObject* for the objects, in the order in which the modules were added.
 *
 * Errors in a step that LLVM treats as fatal (e.g. an invalid module that survived the checks of the add function) end the process
 * with a message of LLVM, the legacy code generator has no way to report them.
 */
#include <cstddef>
#include <cstring>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <llvm-c/Core.h>
#include <llvm-c/TargetMachine.h>

#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ModuleSummaryIndex.h>
#include <llvm/IR/PassManager.h>
#include <llvm/LTO/legacy/ThinLTOCodeGenerator.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/CodeGen.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/Transforms/IPO/ThinLTOBitcodeWriter.h>

extern "C" {
using SpiceThinLTORef = struct SpiceThinLTOOpaque *;
}

namespace {

struct ThinLTO {
  llvm::ThinLTOCodeGenerator generator;
  // The generator reads the modules from memory, that it does not own, so the bitcode of every module has to stay alive until
  // run() is done. A deque does not move its elements
  std::deque<std::string> bitcode;
  // The generator keeps the identifiers of the modules as string views, so they live as long as the generator as well
  std::deque<std::string> identifiers;
  bool ran = false;
};

ThinLTO *unwrap(SpiceThinLTORef ref) { return reinterpret_cast<ThinLTO *>(ref); }

LLVMBool fail(char **errorMessage, const std::string &message) {
  if (errorMessage)
    *errorMessage = LLVMCreateMessage(message.c_str());
  return 1;
}

std::optional<llvm::Reloc::Model> toRelocModel(LLVMRelocMode mode) {
  switch (mode) {
  case LLVMRelocStatic:
    return llvm::Reloc::Static;
  case LLVMRelocPIC:
    return llvm::Reloc::PIC_;
  case LLVMRelocDynamicNoPic:
    return llvm::Reloc::DynamicNoPIC;
  case LLVMRelocROPI:
    return llvm::Reloc::ROPI;
  case LLVMRelocRWPI:
    return llvm::Reloc::RWPI;
  case LLVMRelocROPI_RWPI:
    return llvm::Reloc::ROPI_RWPI;
  default:
    return std::nullopt; // The default of the target
  }
}

llvm::CodeGenOptLevel toCodeGenOptLevel(LLVMCodeGenOptLevel level) {
  switch (level) {
  case LLVMCodeGenLevelNone:
    return llvm::CodeGenOptLevel::None;
  case LLVMCodeGenLevelLess:
    return llvm::CodeGenOptLevel::Less;
  case LLVMCodeGenLevelAggressive:
    return llvm::CodeGenOptLevel::Aggressive;
  default:
    return llvm::CodeGenOptLevel::Default;
  }
}

} // namespace

extern "C" {

/* Serialize a module to bitcode with the module summary, which ThinLTO needs. It is what clang emits for -flto=thin, and it is
 * the same as running the ThinLTOBitcodeWriter pass: a module with type metadata (CFI, whole program devirtualization) is
 * split in two, which the code generator cannot handle, but the Spice compiler emits no such metadata.
 * The module is only read, so modules of different contexts can be written in parallel. The buffer has to be released with
 * LLVMDisposeMemoryBuffer. Returns null on failure. */
LLVMMemoryBufferRef SpiceThinLTOWriteBitcode(LLVMModuleRef module, char **errorMessage) {
  llvm::Module *mod = llvm::unwrap(module);
  std::string buffer;
  llvm::raw_string_ostream stream(buffer);

  llvm::PassBuilder passBuilder;
  llvm::LoopAnalysisManager loopAnalyses;
  llvm::FunctionAnalysisManager functionAnalyses;
  llvm::CGSCCAnalysisManager cgsccAnalyses;
  llvm::ModuleAnalysisManager moduleAnalyses;
  passBuilder.registerModuleAnalyses(moduleAnalyses);
  passBuilder.registerCGSCCAnalyses(cgsccAnalyses);
  passBuilder.registerFunctionAnalyses(functionAnalyses);
  passBuilder.registerLoopAnalyses(loopAnalyses);
  passBuilder.crossRegisterProxies(loopAnalyses, functionAnalyses, cgsccAnalyses, moduleAnalyses);

  llvm::ModulePassManager passManager;
  passManager.addPass(llvm::ThinLTOBitcodeWriterPass(stream, nullptr));
  passManager.run(*mod, moduleAnalyses);
  stream.flush();
  if (buffer.empty()) {
    fail(errorMessage, "The bitcode of module '" + mod->getName().str() + "' is empty");
    return nullptr;
  }
  return LLVMCreateMemoryBufferWithMemoryRangeCopy(buffer.data(), buffer.size(), mod->getName().str().c_str());
}

/* Create a code generator. The code generation settings apply to all modules:
 *   cpu, features  Target CPU and feature string, e.g. "generic" and "+sse4.2". Null or empty for none
 *   relocMode      Relocation model. LLVMRelocDefault for the default of the target
 *   codeGenLevel   Level of the code generation optimizations
 *   optLevel       Level of the IR pipeline that optimizes the modules after the import, from 0 to 3
 * The triple comes from the first module that is added. */
SpiceThinLTORef SpiceThinLTOCreate(const char *cpu, const char *features, LLVMRelocMode relocMode, LLVMCodeGenOptLevel codeGenLevel,
                                   unsigned optLevel) {
  auto *thinLto = new ThinLTO();
  if (cpu && *cpu)
    thinLto->generator.setCpu(cpu);
  if (features && *features)
    thinLto->generator.setAttr(features);
  thinLto->generator.setTargetOptions(llvm::TargetOptions());
  thinLto->generator.setCodePICModel(toRelocModel(relocMode));
  thinLto->generator.setCodeGenOptLevel(toCodeGenOptLevel(codeGenLevel));
  thinLto->generator.setOptLevel(optLevel);
  return reinterpret_cast<SpiceThinLTORef>(thinLto);
}

void SpiceThinLTODispose(SpiceThinLTORef ref) { delete unwrap(ref); }

/* Directory, where the generator saves the intermediate bitcode of every module (`<id>.thinlto.bc` with the index, `.promoted.bc`,
 * `.imported.bc` and `.opt.bc`), for debugging. Has to be set before the run */
void SpiceThinLTOSetSaveTempsDir(SpiceThinLTORef ref, const char *path) { unwrap(ref)->generator.setSaveTempsDir(path); }

/* Directory of the cache, where the generator stores the objects by the hash of the module and its imports, so unchanged modules
 * are not compiled again. Has to be set before the run. A path that is empty disables the cache */
void SpiceThinLTOSetCacheDir(SpiceThinLTORef ref, const char *path) { unwrap(ref)->generator.setCacheDir(path); }

/* Add a module, given as bitcode with module summary (SpiceThinLTOWriteBitcode). The bitcode is copied. The identifier has to be
 * unique among the modules. Returns true on failure, e.g. if the data is no bitcode, or if it has no summary */
LLVMBool SpiceThinLTOAddModule(SpiceThinLTORef ref, const char *identifier, LLVMMemoryBufferRef bitcode, char **errorMessage) {
  ThinLTO *thinLto = unwrap(ref);
  const std::string id = identifier;
  const llvm::MemoryBufferRef buffer = llvm::unwrap(bitcode)->getMemBufferRef();
  if (thinLto->ran)
    return fail(errorMessage, "Modules cannot be added after the run");
  // The code generator ends the process if a module is malformed, so the module is checked here, where an error can be reported
  llvm::Expected<std::string> triple = llvm::getBitcodeTargetTriple(buffer);
  if (!triple)
    return fail(errorMessage, "Module '" + id + "' is no valid bitcode: " + llvm::toString(triple.takeError()));
  // The summary is what ThinLTO builds its index of, and its absence is one of the errors that end the process otherwise
  llvm::Expected<std::unique_ptr<llvm::ModuleSummaryIndex>> summary = llvm::getModuleSummaryIndex(buffer);
  if (!summary)
    return fail(errorMessage, "The bitcode of module '" + id + "' has no valid module summary: " + llvm::toString(summary.takeError()));

  thinLto->bitcode.emplace_back(buffer.getBufferStart(), buffer.getBufferSize());
  thinLto->identifiers.emplace_back(id);
  thinLto->generator.addModule(thinLto->identifiers.back(), thinLto->bitcode.back());
  return 0;
}

/* Keep a symbol, that code outside of the added modules references or that the program needs under its name (e.g. `main`):
 * it is neither internalized nor removed as dead code. Has to be called before the run */
void SpiceThinLTOPreserveSymbol(SpiceThinLTORef ref, const char *name, size_t length) {
  unwrap(ref)->generator.preserveSymbol(llvm::StringRef(name, length));
}

/* Like SpiceThinLTOPreserveSymbol, for a symbol of the modules that is referenced by a module that is not added, but is not
 * called by name from other code: it may be promoted and renamed, but stays. Has to be called before the run */
void SpiceThinLTOCrossReferenceSymbol(SpiceThinLTORef ref, const char *name, size_t length) {
  unwrap(ref)->generator.crossReferenceSymbol(llvm::StringRef(name, length));
}

/* Run all steps of ThinLTO on the added modules: the index, the import, the optimization and the code generation of every
 * module, on a thread pool. Returns true on failure */
LLVMBool SpiceThinLTORun(SpiceThinLTORef ref, char **errorMessage) {
  ThinLTO *thinLto = unwrap(ref);
  if (thinLto->ran)
    return fail(errorMessage, "The run was done already");
  if (thinLto->bitcode.empty())
    return fail(errorMessage, "No modules were added");
  thinLto->ran = true;
  thinLto->generator.run();
  if (thinLto->generator.getProducedBinaries().size() != thinLto->bitcode.size())
    return fail(errorMessage, "ThinLTO produced " + std::to_string(thinLto->generator.getProducedBinaries().size()) +
                                  " objects for " + std::to_string(thinLto->bitcode.size()) + " modules");
  return 0;
}

/* Number of objects after the run: one per added module */
size_t SpiceThinLTOGetObjectCount(SpiceThinLTORef ref) { return unwrap(ref)->generator.getProducedBinaries().size(); }

/* Object of the module with the index, in the order in which the modules were added. The data lives as long as the generator and
 * is not null-terminated */
const char *SpiceThinLTOGetObjectStart(SpiceThinLTORef ref, size_t index) {
  return unwrap(ref)->generator.getProducedBinaries()[index]->getBufferStart();
}

size_t SpiceThinLTOGetObjectSize(SpiceThinLTORef ref, size_t index) {
  return unwrap(ref)->generator.getProducedBinaries()[index]->getBufferSize();
}

} // extern "C"
