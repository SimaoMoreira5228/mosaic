#include "llvm/Support/Error.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/WindowsManifest/WindowsManifestMerger.h"

#include <memory>
#include <string>

namespace llvm {

char windows_manifest::WindowsManifestError::ID = 0;

namespace windows_manifest {

WindowsManifestError::WindowsManifestError(const Twine& message)
    : Msg(message.str()) {}

void WindowsManifestError::log(raw_ostream& output) const {
    output << Msg;
}

class WindowsManifestMerger::WindowsManifestMergerImpl {
public:
    Error merge(MemoryBufferRef) {
        return make_error<WindowsManifestError>("no libxml2");
    }

    std::unique_ptr<MemoryBuffer> getMergedManifest() {
        return nullptr;
    }
};

bool isAvailable() {
    return false;
}

} // namespace windows_manifest

WindowsManifestMerger::WindowsManifestMerger()
    : Impl(std::make_unique<WindowsManifestMergerImpl>()) {}

WindowsManifestMerger::~WindowsManifestMerger() = default;

Error WindowsManifestMerger::merge(MemoryBufferRef manifest) {
    return Impl->merge(manifest);
}

std::unique_ptr<MemoryBuffer> WindowsManifestMerger::getMergedManifest() {
    return Impl->getMergedManifest();
}

} // namespace llvm
