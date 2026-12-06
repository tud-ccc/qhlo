//===---- IncludeResolver.cpp -  OpenQASM Include Resolution --------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/parsing/IncludeResolver.h"

#include <cassert>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/Support/ErrorOr.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/Path.h>
#include <system_error>

namespace quantum::frontend {

static std::string getSourceIdentity(llvm::StringRef filename)
{
    if (filename.empty() || filename == "-" || filename.starts_with("<"))
        return filename.str();

    // Resolve symlinks as well as dot components so alternate spellings cannot
    // evade cycle detection. Keep diagnostic filenames independent of identity.
    llvm::SmallString<256> path;
    if (!llvm::sys::fs::real_path(filename, path)) return path.str().str();
    path = filename;
    if (llvm::sys::fs::make_absolute(path)) return filename.str();
    llvm::sys::path::remove_dots(path, true);
    return path.str().str();
}

bool IncludeResolver::isSourceActive(llvm::StringRef filename) const
{ return llvm::is_contained(activeSources, getSourceIdentity(filename)); }

void IncludeResolver::enterSource(llvm::StringRef filename)
{
    assert(!isSourceActive(filename) && "recursive include must be rejected");
    activeSources.push_back(getSourceIdentity(filename));
}

void IncludeResolver::leaveSource()
{
    assert(!activeSources.empty() && "no source is active");
    activeSources.pop_back();
}

void IncludeResolver::addFallback(
    llvm::StringRef name,
    llvm::StringRef source,
    llvm::StringRef logicalFilename)
{
    fallbacks.try_emplace(
        name,
        ResolvedInclude{
            .filename = logicalFilename.str(),
            .source = source.str(),
        });
}

void IncludeResolver::addSearchPath(llvm::StringRef path)
{ searchPaths.push_back(path.str()); }

static llvm::ErrorOr<ResolvedInclude> readIncludeFile(llvm::StringRef path)
{
    auto buffer = llvm::MemoryBuffer::getFile(path);
    if (!buffer) return buffer.getError();
    return ResolvedInclude{path.str(), (*buffer)->getBuffer().str()};
}

static llvm::Error includeReadError(llvm::StringRef path, std::error_code error)
{
    return llvm::createStringError(
        error,
        "cannot open include file '%s'",
        path.str().c_str());
}

llvm::Expected<ResolvedInclude> IncludeResolver::resolve(
    llvm::StringRef includeName,
    llvm::StringRef includingFile) const
{
    if (llvm::sys::path::is_absolute(includeName)) {
        auto result = readIncludeFile(includeName);
        if (!result) return includeReadError(includeName, result.getError());
        return std::move(*result);
    }

    llvm::SmallVector<llvm::SmallString<256>, 2> candidates;
    if (!includingFile.empty() && !includingFile.starts_with("<")) {
        llvm::SmallString<256> path(includingFile);
        llvm::sys::path::remove_filename(path);
        llvm::sys::path::append(path, includeName);
        candidates.push_back(std::move(path));
    }
    for (const std::string &searchPath : searchPaths) {
        llvm::SmallString<256> path(searchPath);
        llvm::sys::path::append(path, includeName);
        candidates.push_back(std::move(path));
    }
    for (const auto &path : candidates) {
        auto result = readIncludeFile(path);
        if (result) return std::move(*result);
        auto error = result.getError();
        // Only absent candidates permit trying another source.
        if (error != std::errc::no_such_file_or_directory
            && error != std::errc::not_a_directory)
            return includeReadError(path, error);
    }
    if (auto it = fallbacks.find(includeName); it != fallbacks.end())
        return it->second;

    return llvm::createStringError(
        llvm::inconvertibleErrorCode(),
        "could not resolve include '%s'",
        includeName.str().c_str());
}

} // namespace quantum::frontend
