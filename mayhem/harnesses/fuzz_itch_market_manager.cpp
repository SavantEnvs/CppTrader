// Fuzz an ITCH 5.0 feed driving the CppTrader order book, as examples/market_manager.cpp
// does: StockDirectory -> AddSymbol/AddOrderBook, AddOrder(MPID) -> AddOrder(Limit),
// OrderExecuted(WithPrice) -> ExecuteOrder, OrderCancel -> ReduceOrder,
// OrderDelete -> DeleteOrder, OrderReplace -> ReplaceOrder.
// Input: byte 0 bit 0 turns matching on (MarketManager::EnableMatching, off by default),
// the rest is the raw ITCH byte stream given to ITCHHandler::Process.
// The handler and market are created per input; nothing survives an iteration.
#include "trader/matching/market_manager.h"
#include "trader/providers/nasdaq/itch_handler.h"

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace CppTrader::ITCH;
using namespace CppTrader::Matching;

namespace {

class FeedHandler : public ITCHHandler
{
public:
    explicit FeedHandler(MarketManager& market) : _market(market) {}

protected:
    bool onMessage(const StockDirectoryMessage& message) override
    {
        Symbol symbol(message.StockLocate, message.Stock);
        _market.AddSymbol(symbol);
        _market.AddOrderBook(symbol);
        return true;
    }
    bool onMessage(const AddOrderMessage& message) override
    {
        _market.AddOrder(Order::Limit(message.OrderReferenceNumber, message.StockLocate, (message.BuySellIndicator == 'B') ? OrderSide::BUY : OrderSide::SELL, message.Price, message.Shares));
        return true;
    }
    bool onMessage(const AddOrderMPIDMessage& message) override
    {
        _market.AddOrder(Order::Limit(message.OrderReferenceNumber, message.StockLocate, (message.BuySellIndicator == 'B') ? OrderSide::BUY : OrderSide::SELL, message.Price, message.Shares));
        return true;
    }
    bool onMessage(const OrderExecutedMessage& message) override
    {
        _market.ExecuteOrder(message.OrderReferenceNumber, message.ExecutedShares);
        return true;
    }
    bool onMessage(const OrderExecutedWithPriceMessage& message) override
    {
        _market.ExecuteOrder(message.OrderReferenceNumber, message.ExecutionPrice, message.ExecutedShares);
        return true;
    }
    bool onMessage(const OrderCancelMessage& message) override
    {
        _market.ReduceOrder(message.OrderReferenceNumber, message.CanceledShares);
        return true;
    }
    bool onMessage(const OrderDeleteMessage& message) override
    {
        _market.DeleteOrder(message.OrderReferenceNumber);
        return true;
    }
    bool onMessage(const OrderReplaceMessage& message) override
    {
        _market.ReplaceOrder(message.OriginalOrderReferenceNumber, message.NewOrderReferenceNumber, message.Price, message.Shares);
        return true;
    }

private:
    MarketManager& _market;
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (size < 1)
        return 0;
    MarketHandler market_handler;
    MarketManager market(market_handler);
    if (data[0] & 1)
        market.EnableMatching();

    std::vector<uint8_t> stream(data + 1, data + size);  // Process() takes a non-const buffer
    FeedHandler feed(market);
    feed.Process(stream.data(), stream.size());
    return 0;
}
