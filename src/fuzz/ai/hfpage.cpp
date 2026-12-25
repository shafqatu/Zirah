// fuzz-ai-hfpage: the AI service's reading of Hugging Face's answers about a
// model (src/ai/aid/hfpage.h: hf::pageFiles, a page's .gguf files with their
// sizes and fingerprints; hf::copies, a model's .gguf copies), as zirah-aid
// (root) runs them in lookUp() and copiesOf() on what huggingface.co sent.
// The bytes are the answer; a page's answer is an object, the copies' an
// array, so each input goes to both.
#include "hfpage.h"

#include <QJsonDocument>

#include <cmath>
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const QByteArray body = QByteArray::fromRawData(reinterpret_cast<const char *>(data), qsizetype(size));
    // lookUp(): the answer read whole (at most 32 MB), as an object
    const QJsonObject info = QJsonDocument::fromJson(body).object();
    // (a computer with 8 GB and no graphics card of its own, as fits() has it)
    const hf::Files page = hf::pageFiles(info, [](double need) { return need <= 8.0 / 2 + 1; });
    if (page.files.size() > 200 || page.kept.size() > page.files.size()) __builtin_trap();
    // What AddLink() takes from a kept file later: its size back as a number
    for (const QJsonValue &v : page.kept) {
        const double bytes = v.toObject().value(QLatin1String("bytes")).toDouble();
        if (!(bytes > 0) || !std::isfinite(bytes)) __builtin_trap();   // kept only with a size
        (void)gguf::memoryFor(gguf::needGB(qint64(bytes)));
    }
    // copiesOf(): its answer, as an array
    const QJsonArray copies = hf::copies(body, QStringLiteral("example-org/Tiny-Model-1B"));
    if (copies.size() > 6) __builtin_trap();
    return 0;
}
