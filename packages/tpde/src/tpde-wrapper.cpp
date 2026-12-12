/* C API wrapper around the TPDE LLVM back end (tpde-llvm/LLVMCompiler.hpp).
 *
 * TPDE only offers a C++ API, so Spice can't bind to it directly. These functions expose it in the style of the
 * LLVM C API: they take the LLVM C handles, return true on failure and hand out error messages, that have to be
 * released with LLVMDisposeMessage.
 *
 * TPDE emits ELF objects for x86_64 and aarch64 only, so it is only used on Linux. The TPDE headers and libraries both
 * come from the TPDE_FLAGS environment variable (see linker-flags.spice), so the headers are only visible if the libraries
 * are linked as well. Otherwise, the functions are stubs, that report TPDE as unavailable.
 */
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <llvm-c/Core.h>

#if defined(__linux__) && __has_include(<tpde-llvm/LLVMCompiler.hpp>)
#define SPICE_TPDE_AVAILABLE 1
#include <dlfcn.h>
#include <llvm/IR/GlobalValue.h>
#include <llvm/IR/Module.h>
#include <llvm/TargetParser/Triple.h>
#include <tpde-llvm/LLVMCompiler.hpp>
#else
#define SPICE_TPDE_AVAILABLE 0
#endif

extern "C" {
typedef struct TPDEOpaqueCompiler *TPDECompilerRef;
typedef struct TPDEOpaqueMapper *TPDEMapperRef;
/* Resolves the address of an external symbol, that the compiled module references. Returns null if it is unknown */
typedef void *(*TPDESymbolResolver)(const char *name);
}

namespace {

#if SPICE_TPDE_AVAILABLE
// Compile the module to an ELF object in the given buffer. Returns true on success
bool compileModule(TPDECompilerRef compiler, LLVMModuleRef module, std::vector<uint8_t> &buffer, char **errorMessage) {
  llvm::Module *mod = llvm::unwrap(module);
  if (!reinterpret_cast<tpde_llvm::LLVMCompiler *>(compiler)->compile_to_elf(*mod, buffer)) {
    const std::string message = "TPDE failed to compile module '" + mod->getName().str() + "'";
    *errorMessage = LLVMCreateMessage(message.c_str());
    return false;
  }
  return true;
}

// Handle of a mapped module. Handles can be cloned, they share the mapping, which is released with the last handle
using MapperHandle = std::shared_ptr<tpde_llvm::JITMapper>;

// Compile the module and map it into memory. The resolver resolves references to external symbols. Returns true on success
bool compileAndMapModule(TPDECompilerRef compiler, LLVMModuleRef module, std::function<void *(std::string_view)> resolver,
                         TPDEMapperRef *outMapper, char **errorMessage) {
  llvm::Module *mod = llvm::unwrap(module);
  tpde_llvm::JITMapper mapper =
      reinterpret_cast<tpde_llvm::LLVMCompiler *>(compiler)->compile_and_map(*mod, std::move(resolver));
  if (!mapper) {
    const std::string message = "TPDE failed to compile and map module '" + mod->getName().str() + "'";
    *errorMessage = LLVMCreateMessage(message.c_str());
    return false;
  }
  *outMapper = reinterpret_cast<TPDEMapperRef>(new MapperHandle(std::make_shared<tpde_llvm::JITMapper>(std::move(mapper))));
  return true;
}
#else
// Report, that the bindings are not backed by TPDE. Returns true, like the failing API functions
LLVMBool reportUnavailable(char **errorMessage) {
  *errorMessage = LLVMCreateMessage("The TPDE bindings were built without TPDE");
  return 1;
}
#endif

} // namespace

extern "C" {

/* Check if this build of the bindings is backed by TPDE */
LLVMBool TPDEIsAvailable(void) { return SPICE_TPDE_AVAILABLE; }

#if SPICE_TPDE_AVAILABLE

/* Create a compiler for the given target triple. Returns null if TPDE does not support the triple */
TPDECompilerRef TPDECreateCompiler(const char *triple) {
  std::unique_ptr<tpde_llvm::LLVMCompiler> compiler = tpde_llvm::LLVMCompiler::create(llvm::Triple(triple));
  return reinterpret_cast<TPDECompilerRef>(compiler.release());
}

/* Dispose a compiler, that was created with TPDECreateCompiler */
void TPDEDisposeCompiler(TPDECompilerRef compiler) { delete reinterpret_cast<tpde_llvm::LLVMCompiler *>(compiler); }

/* Compile the module to an ELF object file. The module might be modified during compilation */
LLVMBool TPDECompileToObjectFile(TPDECompilerRef compiler, LLVMModuleRef module, const char *filename, char **errorMessage) {
  std::vector<uint8_t> buffer;
  if (!compileModule(compiler, module, buffer, errorMessage))
    return 1;
  FILE *file = std::fopen(filename, "wb");
  if (file == nullptr) {
    const std::string message = "File '" + std::string(filename) + "' could not be opened";
    *errorMessage = LLVMCreateMessage(message.c_str());
    return 1;
  }
  const size_t written = std::fwrite(buffer.data(), 1, buffer.size(), file);
  const bool closeFailed = std::fclose(file) != 0;
  if (written != buffer.size() || closeFailed) {
    const std::string message = "File '" + std::string(filename) + "' could not be written";
    *errorMessage = LLVMCreateMessage(message.c_str());
    return 1;
  }
  return 0;
}

/* Compile the module to an ELF object in memory. The module might be modified during compilation */
LLVMBool TPDECompileToMemoryBuffer(TPDECompilerRef compiler, LLVMModuleRef module, LLVMMemoryBufferRef *outMemBuf,
                                   char **errorMessage) {
  std::vector<uint8_t> buffer;
  if (!compileModule(compiler, module, buffer, errorMessage))
    return 1;
  const char *data = reinterpret_cast<const char *>(buffer.data());
  *outMemBuf = LLVMCreateMemoryBufferWithMemoryRangeCopy(data, buffer.size(), "tpde-object");
  return 0;
}

/* Compile the module and map it into memory. External symbols are resolved with the given resolver, or if it is null, within
 * the symbols of the running process. The module might be modified during compilation. Release the mapper with
 * TPDEDisposeMapper, the mapped code is only valid until then */
LLVMBool TPDECompileAndMap(TPDECompilerRef compiler, LLVMModuleRef module, TPDESymbolResolver resolver,
                           TPDEMapperRef *outMapper, char **errorMessage) {
  *outMapper = nullptr;
  auto resolve = [resolver](std::string_view name) -> void * {
    const std::string nameStr(name);
    return resolver != nullptr ? resolver(nameStr.c_str()) : dlsym(RTLD_DEFAULT, nameStr.c_str());
  };
  return compileAndMapModule(compiler, module, resolve, outMapper, errorMessage) ? 0 : 1;
}

/* Like TPDECompileAndMap, but resolves external symbols within the running process */
LLVMBool TPDECompileAndMapDefault(TPDECompilerRef compiler, LLVMModuleRef module, TPDEMapperRef *outMapper,
                                  char **errorMessage) {
  return TPDECompileAndMap(compiler, module, nullptr, outMapper, errorMessage);
}

/* Get another handle of a mapper, that shares the mapped code. The code is released with the last handle */
TPDEMapperRef TPDECloneMapper(TPDEMapperRef mapper) {
  return reinterpret_cast<TPDEMapperRef>(new MapperHandle(*reinterpret_cast<MapperHandle *>(mapper)));
}

/* Dispose a mapper handle. The mapped code is released with the last handle */
void TPDEDisposeMapper(TPDEMapperRef mapper) { delete reinterpret_cast<MapperHandle *>(mapper); }

/* Get the address of a global (function or variable) of the compiled module. Returns null if the value is not a global */
void *TPDEMapperLookupGlobal(TPDEMapperRef mapper, LLVMValueRef global) {
  auto *globalValue = llvm::dyn_cast_or_null<llvm::GlobalValue>(llvm::unwrap(global));
  if (globalValue == nullptr)
    return nullptr;
  return (*reinterpret_cast<MapperHandle *>(mapper))->lookup_global(globalValue);
}

#else

/* Stub: TPDE is not available, so there is no compiler for any triple */
TPDECompilerRef TPDECreateCompiler(const char *) { return nullptr; }

/* Stub: there is no compiler to dispose */
void TPDEDisposeCompiler(TPDECompilerRef) {}

/* Stub: report, that TPDE is not available */
LLVMBool TPDECompileToObjectFile(TPDECompilerRef, LLVMModuleRef, const char *, char **errorMessage) {
  return reportUnavailable(errorMessage);
}

/* Stub: report, that TPDE is not available */
LLVMBool TPDECompileToMemoryBuffer(TPDECompilerRef, LLVMModuleRef, LLVMMemoryBufferRef *outMemBuf, char **errorMessage) {
  *outMemBuf = nullptr;
  return reportUnavailable(errorMessage);
}

/* Stub: report, that TPDE is not available */
LLVMBool TPDECompileAndMap(TPDECompilerRef, LLVMModuleRef, TPDESymbolResolver, TPDEMapperRef *outMapper,
                           char **errorMessage) {
  *outMapper = nullptr;
  return reportUnavailable(errorMessage);
}

/* Stub: report, that TPDE is not available */
LLVMBool TPDECompileAndMapDefault(TPDECompilerRef, LLVMModuleRef, TPDEMapperRef *outMapper, char **errorMessage) {
  *outMapper = nullptr;
  return reportUnavailable(errorMessage);
}

/* Stub: there is no mapper, that could be cloned */
TPDEMapperRef TPDECloneMapper(TPDEMapperRef) { return nullptr; }

/* Stub: there is no mapper to dispose */
void TPDEDisposeMapper(TPDEMapperRef) {}

/* Stub: there is no mapper to look up globals in */
void *TPDEMapperLookupGlobal(TPDEMapperRef, LLVMValueRef) { return nullptr; }

#endif

} // extern "C"
