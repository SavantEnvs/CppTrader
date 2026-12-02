// Fuzz the NASDAQ ITCH 5.0 feed parser: ITCHHandler::Process(buffer, size).
// Input = a raw ITCH byte stream (2-byte big-endian length + message, repeated), the same
// bytes examples/itch_handler.cpp reads from stdin. Every decoded message is formatted
// with the library's operator<< into a discarding stream so the printers run too.
// The first byte picks a split point: the stream is fed once whole to one handler and in
// two chunks to a second, fresh handler, so Process()'s partial-message cache is exercised.
// Handlers are created per input; nothing survives an iteration.
#include "trader/providers/nasdaq/itch_handler.h"

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <streambuf>
#include <vector>

using namespace CppTrader::ITCH;

namespace {

class NullBuf : public std::streambuf
{
protected:
    int_type overflow(int_type c) override { return traits_type::not_eof(c); }
    std::streamsize xsputn(const char*, std::streamsize n) override { return n; }
};

class FuzzITCHHandler : public ITCHHandler
{
public:
    FuzzITCHHandler() : _out(&_buf) {}

protected:
#define CT_ON(T) bool onMessage(const T& message) override { _out << message; return true; }
    CT_ON(SystemEventMessage)
    CT_ON(StockDirectoryMessage)
    CT_ON(StockTradingActionMessage)
    CT_ON(RegSHOMessage)
    CT_ON(MarketParticipantPositionMessage)
    CT_ON(MWCBDeclineMessage)
    CT_ON(MWCBStatusMessage)
    CT_ON(IPOQuotingMessage)
    CT_ON(AddOrderMessage)
    CT_ON(AddOrderMPIDMessage)
    CT_ON(OrderExecutedMessage)
    CT_ON(OrderExecutedWithPriceMessage)
    CT_ON(OrderCancelMessage)
    CT_ON(OrderDeleteMessage)
    CT_ON(OrderReplaceMessage)
    CT_ON(TradeMessage)
    CT_ON(CrossTradeMessage)
    CT_ON(BrokenTradeMessage)
    CT_ON(NOIIMessage)
    CT_ON(RPIIMessage)
    CT_ON(LULDAuctionCollarMessage)
    CT_ON(UnknownMessage)
#undef CT_ON

private:
    NullBuf _buf;
    std::ostream _out;
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (size < 1)
        return 0;
    size_t split = data[0];
    std::vector<uint8_t> stream(data + 1, data + size);  // Process() takes a non-const buffer

    {
        FuzzITCHHandler whole;
        whole.Process(stream.data(), stream.size());
    }
    {
        std::vector<uint8_t> copy = stream;
        if (split > copy.size()) split = copy.size();
        FuzzITCHHandler chunked;
        chunked.Process(copy.data(), split);
        chunked.Process(copy.data() + split, copy.size() - split);
    }
    return 0;
}
