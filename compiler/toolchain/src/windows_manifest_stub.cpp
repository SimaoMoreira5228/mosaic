#include "llvm/Support/Error.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/WindowsManifest/WindowsManifestMerger.h"

#include <memory>

using namespace llvm;
using namespace llvm::windows_manifest;

char WindowsManifestError::ID = 0;

WindowsManifestError::WindowsManifestError(const Twine& message) : Msg(message.str()) {
}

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

bool windows_manifest::isAvailable() {
    return false;
}

WindowsManifestMerger::WindowsManifestMerger() :
    Impl(std::make_unique<WindowsManifestMergerImpl>()) {
}

WindowsManifestMerger::~WindowsManifestMerger() = default;

Error WindowsManifestMerger::merge(MemoryBufferRef manifest) {
    return Impl->merge(manifest);
}

std::unique_ptr<MemoryBuffer> WindowsManifestMerger::getMergedManifest() {
    return Impl->getMergedManifest();
}
