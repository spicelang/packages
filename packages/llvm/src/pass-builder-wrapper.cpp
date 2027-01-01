/* C API around the pass builder of LLVM, which the PassBuilder type of the bindings runs its pipelines with.
 *
 * It replaces LLVMRunPasses and the LLVMPassBuilderOptions of llvm-c/Transforms/PassBuilder.h, because these cannot pass PGOOptions to
 * the pass builder, and only with them the default and the pre-link pipelines do profile-guided optimization. The options of the C API
 * are opaque and have no getters, so they cannot be extended from the outside either. Keep SpiceRunPasses in sync with runPasses in
 * llvm/lib/Passes/PassBuilderBindings.cpp, it only differs in the PGOOptions and in the alias analysis pipeline, that is not bound.
 */
#include <memory>
#include <optional>
#include <string>

#include <llvm-c/Core.h>
#include <llvm-c/Error.h>
#include <llvm-c/TargetMachine.h>

#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IR/PassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Passes/StandardInstrumentations.h>
#include <llvm/ProfileData/InstrProfReader.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/PGOOptions.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Target/TargetMachine.h>

extern "C" {
using SpicePassBuilderOptionsRef = struct SpicePassBuilderOptionsOpaque *;
}

namespace {

struct PassBuilderOptions {
  bool debugLogging = false;
  bool verifyEach = false;
  llvm::PipelineTuningOptions tuning;
  std::optional<llvm::PGOOptions> pgo;
};

PassBuilderOptions *unwrap(SpicePassBuilderOptionsRef ref) { return reinterpret_cast<PassBuilderOptions *>(ref); }

llvm::PGOOptions createPGOOptions(const char *path, llvm::PGOOptions::PGOAction action) {
  return llvm::PGOOptions(path, /*CSProfileGenFile=*/"", /*ProfileRemappingFile=*/"", /*MemoryProfile=*/"", action);
}

/* The checks that the PGOInstrumentationUse pass does on the profile. Returns an empty string for a usable profile */
std::string checkProfile(const char *path) {
  const llvm::IntrusiveRefCntPtr<llvm::vfs::FileSystem> fileSystem = llvm::vfs::getRealFileSystem();
  llvm::Expected<std::unique_ptr<llvm::IndexedInstrProfReader>> reader = llvm::IndexedInstrProfReader::create(path, *fileSystem);
  if (!reader)
    return llvm::toString(reader.takeError());
  if (!(*reader)->isIRLevelProfile())
    return "not an IR level instrumentation profile";
  if ((*reader)->functionEntryOnly())
    return "function entry profiles are not supported for the optimization";
  return "";
}

} // namespace

extern "C" {

SpicePassBuilderOptionsRef SpicePassBuilderOptionsCreate(void) {
  return reinterpret_cast<SpicePassBuilderOptionsRef>(new PassBuilderOptions());
}

void SpicePassBuilderOptionsDispose(SpicePassBuilderOptionsRef ref) { delete unwrap(ref); }

void SpicePassBuilderOptionsSetVerifyEach(SpicePassBuilderOptionsRef ref, LLVMBool enabled) { unwrap(ref)->verifyEach = enabled; }

void SpicePassBuilderOptionsSetDebugLogging(SpicePassBuilderOptionsRef ref, LLVMBool enabled) { unwrap(ref)->debugLogging = enabled; }

void SpicePassBuilderOptionsSetLoopInterleaving(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.LoopInterleaving = enabled;
}

void SpicePassBuilderOptionsSetLoopVectorization(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.LoopVectorization = enabled;
}

void SpicePassBuilderOptionsSetSLPVectorization(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.SLPVectorization = enabled;
}

void SpicePassBuilderOptionsSetLoopUnrolling(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.LoopUnrolling = enabled;
}

void SpicePassBuilderOptionsSetLicmMssaNoAccForPromotionCap(SpicePassBuilderOptionsRef ref, unsigned cap) {
  unwrap(ref)->tuning.LicmMssaNoAccForPromotionCap = cap;
}

void SpicePassBuilderOptionsSetCallGraphProfile(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.CallGraphProfile = enabled;
}

void SpicePassBuilderOptionsSetMergeFunctions(SpicePassBuilderOptionsRef ref, LLVMBool enabled) {
  unwrap(ref)->tuning.MergeFunctions = enabled;
}

void SpicePassBuilderOptionsSetInlinerThreshold(SpicePassBuilderOptionsRef ref, int threshold) {
  unwrap(ref)->tuning.InlinerThreshold = threshold;
}

/* Let the pipelines instrument the modules, like -fprofile-generate of clang. The path is where the instrumented program writes its raw
 * profile to, with the patterns of the profile runtime, e.g. `default_%m.profraw`. Empty for the default of the runtime */
void SpicePassBuilderOptionsSetProfileGenerate(SpicePassBuilderOptionsRef ref, const char *path) {
  unwrap(ref)->pgo = createPGOOptions(path, llvm::PGOOptions::IRInstr);
}

/* Let the pipelines optimize the modules with an indexed profile, like -fprofile-use of clang. The pass that reads the profile reports
 * an unusable one to the diagnostic handler of the context, and the default handler ends the process, so the profile is checked here.
 * Returns true on failure, which leaves the options unchanged */
LLVMBool SpicePassBuilderOptionsSetProfileUse(SpicePassBuilderOptionsRef ref, const char *path, char **errorMessage) {
  const std::string error = checkProfile(path);
  if (!error.empty()) {
    if (errorMessage)
      *errorMessage = LLVMCreateMessage(("Cannot use the profile '" + std::string(path) + "': " + error).c_str());
    return 1;
  }
  unwrap(ref)->pgo = createPGOOptions(path, llvm::PGOOptions::IRUse);
  return 0;
}

/* Run a textual pipeline on a module. Returns an error, if the pipeline cannot be parsed */
LLVMErrorRef SpiceRunPasses(LLVMModuleRef module, const char *passes, LLVMTargetMachineRef targetMachine, SpicePassBuilderOptionsRef ref) {
  llvm::Module *mod = llvm::unwrap(module);
  const PassBuilderOptions *options = unwrap(ref);

  llvm::PassInstrumentationCallbacks callbacks;
  llvm::PassBuilder passBuilder(reinterpret_cast<llvm::TargetMachine *>(targetMachine), options->tuning, options->pgo, &callbacks);

  llvm::LoopAnalysisManager loopAnalyses;
  llvm::FunctionAnalysisManager functionAnalyses;
  llvm::CGSCCAnalysisManager cgsccAnalyses;
  llvm::ModuleAnalysisManager moduleAnalyses;
  passBuilder.registerLoopAnalyses(loopAnalyses);
  passBuilder.registerFunctionAnalyses(functionAnalyses);
  passBuilder.registerCGSCCAnalyses(cgsccAnalyses);
  passBuilder.registerModuleAnalyses(moduleAnalyses);
  passBuilder.crossRegisterProxies(loopAnalyses, functionAnalyses, cgsccAnalyses, moduleAnalyses);

  llvm::StandardInstrumentations instrumentations(mod->getContext(), options->debugLogging, options->verifyEach);
  instrumentations.registerCallbacks(callbacks, &moduleAnalyses);

  llvm::ModulePassManager passManager;
  if (options->verifyEach)
    passManager.addPass(llvm::VerifierPass());
  if (llvm::Error error = passBuilder.parsePassPipeline(passManager, passes))
    return llvm::wrap(std::move(error));
  passManager.run(*mod, moduleAnalyses);
  return LLVMErrorSuccess;
}

} // extern "C"
