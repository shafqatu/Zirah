// fuzz-ai-gguf: the AI service's reader of a .gguf model file's header
// (src/ai/aid/gguf.h, gguf::read and what's decided from it), as zirah-aid
// (root) runs it on a file the person hands in (AddFile) or one downloaded
// from Hugging Face (ownChecked). The bytes are the file; it's read three
// times: with its real size, with a size larger than what's there (a file
// cut short after it was measured: the person owns it and can) and smaller.
#include "gguf.h"

#include <QBuffer>
#include <QByteArray>

#include <cstddef>
#include <cstdint>

namespace {
void readAs(const QByteArray &bytes, qint64 size)
{
    QBuffer buf;
    buf.setData(bytes);
    if (!buf.open(QIODevice::ReadOnly)) return;
    const gguf::Info info = gguf::read(buf, size);
    // What the service does with it next (ownChecked, AddFile)
    const QString why = gguf::refusal(info);
    if (why.isEmpty()) {
        (void)gguf::switchableThinking(info);
        (void)gguf::alwaysReasons(info);
        (void)info.name.simplified();
        (void)info.author.simplified().left(40);
    }
    if (info.ok && info.headerBytes > size) __builtin_trap();   // read past the end it was told
    (void)gguf::memoryFor(gguf::needGB(size));
}
}   // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // (not copied: a read past the input's end is ASan's to see)
    const QByteArray bytes = QByteArray::fromRawData(reinterpret_cast<const char *>(data), qsizetype(size));
    readAs(bytes, qint64(size));
    readAs(bytes, qint64(size) + (qint64(1) << 20));
    readAs(bytes, qint64(size) / 2);
    return 0;
}
