/// @file fuzz_http_parser.cpp
/// @brief Fuzzes the HTTP request parser with arbitrary bytes, checking its invariants.

#include "httpparser_p.h"

#include <cstdint>
#include <cstdlib>

namespace {

/// @brief Aborts (so libFuzzer reports the input) if @p condition is false.
void require(bool condition)
{
    if (!condition)
        std::abort();
}

} // namespace

/// @brief libFuzzer entry point: parses @p data as a stream of pipelined requests.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    QtMcp::Http::ParseLimits limits;
    limits.maxHeaderBytes = 4096; // small limits, so the fuzzer reaches them
    limits.maxBodyBytes = 4096;

    QByteArray buffer(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    for (int requests = 0; requests < 64; ++requests) {
        const qsizetype before = buffer.size();
        QtMcp::Http::Request request;
        int status = 0;
        const auto result = QtMcp::Http::parseRequest(&buffer, limits, &request, &status);
        if (result != QtMcp::Http::ParseStatus::Complete) {
            require(result != QtMcp::Http::ParseStatus::Error || (status >= 400 && status < 500));
            require(buffer.size() == before); // nothing is consumed unless a request completes
            break;
        }
        require(buffer.size() < before); // a complete request always consumes input
        require(request.body.size() <= limits.maxBodyBytes);
        require(request.method == request.method.toUpper());
    }

    // The chunk decoder on its own, from every offset in a short prefix.
    const QByteArray raw(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    for (qsizetype from = 0; from < qMin<qsizetype>(raw.size(), 8); ++from) {
        QByteArray out;
        const qsizetype used = QtMcp::Http::decodeChunked(raw, from, 1024, &out);
        require(used >= -1 && used <= raw.size() - from);
        require(out.size() <= 1024);
    }

    (void)QtMcp::Http::bearerTokenMatches(raw, raw.left(raw.size() / 2));
    return 0;
}
