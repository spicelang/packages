/* A cache for the attribute kind ids of LLVM. llvm-c/Core.h only finds the id of an enum attribute by its name, and LLVM compares the
 * name against the names of all attributes one by one. The bindings look the id up for every attribute that they add, which shows up in
 * the profile of a compiler. */
#include <llvm-c/Core.h>
#include <llvm/ADT/StringMap.h>

extern "C" {

unsigned LLVM_GetCachedEnumAttributeKindForName(const char *name, size_t length) {
  // The ids are the same in every context. One cache per thread, so that no lock is needed
  static thread_local llvm::StringMap<unsigned> cache;
  const auto [entry, inserted] = cache.try_emplace(llvm::StringRef(name, length), 0U);
  if (inserted)
    entry->second = LLVMGetEnumAttributeKindForName(name, length);
  return entry->second;
}

} // extern "C"
