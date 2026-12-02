// Fuzz the CppTrader matching engine (MarketManager) with the text command script
// accepted by examples/matching_engine.cpp: one command per line, e.g.
//   add symbol 1 AAPL / add book 1 / enable matching / add limit buy 1 1 100 10 /
//   modify order 1 90 5 / replace order 1 2 95 3 / execute order 2 0 1 / ...
// The grammar is the example's; it is tokenised by hand (no std::regex, no std::stoi
// exceptions) so the fuzzer spends its time in market_manager.cpp / order_book.cpp.
// A fresh MarketManager is built for every input, so no state survives an iteration.
#include "trader/matching/market_manager.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace CppTrader::Matching;

namespace {

// Symbols and order books live in a dense std::vector indexed by symbol id
// (MarketManager::AddSymbol/AddOrderBook resize it to Id + 1), and the library's
// own feed (ITCH StockLocate) provides 16-bit ids. A larger id in `add symbol`
// only measures the allocator, so only that line is capped. Every other command
// passes any 32-bit id through: AddOrderBook/AddOrder bounds-check it themselves
// (SYMBOL_NOT_FOUND / ORDER_BOOK_NOT_FOUND) and never allocate for it.
constexpr uint64_t kMaxSymbolId = 0xFFFF;

bool Num(std::string_view t, uint64_t& out)
{
    if (t.empty())
        return false;
    uint64_t v = 0;
    for (char c : t)
    {
        if (c < '0' || c > '9')
            return false;
        v = v * 10 + (uint64_t)(c - '0');  // wraps like an unchecked decimal parse
    }
    out = v;
    return true;
}

struct Line
{
    std::vector<std::string_view> tok;
    size_t pos = 0;
    bool Word(std::string_view w) { if (pos < tok.size() && tok[pos] == w) { ++pos; return true; } return false; }
    bool N(uint64_t& v) { return pos < tok.size() && Num(tok[pos++], v); }
    bool Sym(uint32_t& v, uint64_t max = 0xFFFFFFFFu) { uint64_t x; if (!N(x) || x > max) return false; v = (uint32_t)x; return true; }
    bool Side(OrderSide& s)
    {
        if (Word("buy")) { s = OrderSide::BUY; return true; }
        if (Word("sell")) { s = OrderSide::SELL; return true; }
        return false;
    }
    bool End() const { return pos == tok.size(); }
};

void Run(MarketManager& market, std::string_view raw)
{
    Line l;
    size_t i = 0;
    while (i < raw.size())
    {
        while (i < raw.size() && raw[i] == ' ') ++i;
        size_t j = i;
        while (j < raw.size() && raw[j] != ' ') ++j;
        if (j > i) l.tok.push_back(raw.substr(i, j - i));
        i = j;
    }
    if (l.tok.empty() || l.tok[0].substr(0, 1) == "#")
        return;

    uint64_t a, b, c, d, e, f;
    uint32_t sym;
    OrderSide side;

    if (l.Word("enable")) { if (l.Word("matching") && l.End()) market.EnableMatching(); return; }
    if (l.Word("disable")) { if (l.Word("matching") && l.End()) market.DisableMatching(); return; }

    if (l.Word("add"))
    {
        if (l.Word("symbol"))
        {
            if (!l.Sym(sym, kMaxSymbolId) || l.pos >= l.tok.size()) return;
            // The rest of the line is the name; Symbol copies 8 bytes from it.
            const char* start = l.tok[l.pos].data();
            std::string_view rest(start, (size_t)(raw.data() + raw.size() - start));
            char name[8];
            std::memset(name, 0, sizeof(name));
            std::memcpy(name, rest.data(), std::min(rest.size(), sizeof(name)));
            market.AddSymbol(Symbol(sym, name));
            return;
        }
        if (l.Word("book"))
        {
            if (!l.Sym(sym) || !l.End()) return;
            char name[8];
            std::memset(name, 0, sizeof(name));
            market.AddOrderBook(Symbol(sym, name));
            return;
        }
        if (l.Word("market"))
        {
            if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.End())
                market.AddOrder(Order::Market(a, sym, side, b));
            return;
        }
        if (l.Word("slippage"))
        {
            if (l.Word("market") && l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.End())
                market.AddOrder(Order::Market(a, sym, side, b, c));
            return;
        }
        OrderTimeInForce tif = OrderTimeInForce::GTC;
        if (l.Word("ioc")) tif = OrderTimeInForce::IOC;
        else if (l.Word("fok")) tif = OrderTimeInForce::FOK;
        else if (l.Word("aon")) tif = OrderTimeInForce::AON;
        if (l.Word("limit"))
        {
            if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.End())
                market.AddOrder(Order::Limit(a, sym, side, b, c, tif));
            return;
        }
        if (tif != OrderTimeInForce::GTC)
            return;
        if (l.Word("stop"))
        {
            if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.End())
                market.AddOrder(Order::Stop(a, sym, side, b, c));
            return;
        }
        if (l.Word("stop-limit"))
        {
            if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.N(d) && l.End())
                market.AddOrder(Order::StopLimit(a, sym, side, b, c, d));
            return;
        }
        if (l.Word("trailing"))
        {
            if (l.Word("stop"))
            {
                if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.N(d) && l.N(e) && l.End())
                    market.AddOrder(Order::TrailingStop(a, sym, side, b, c, (int64_t)d, (int64_t)e));
                return;
            }
            if (l.Word("stop-limit"))
            {
                if (l.Side(side) && l.N(a) && l.Sym(sym) && l.N(b) && l.N(c) && l.N(d) && l.N(e) && l.N(f) && l.End())
                    market.AddOrder(Order::TrailingStopLimit(a, sym, side, b, c, d, (int64_t)e, (int64_t)f));
                return;
            }
        }
        return;
    }

    if (l.Word("delete"))
    {
        if (l.Word("symbol")) { if (l.N(a) && l.End()) market.DeleteSymbol((uint32_t)a); return; }
        if (l.Word("book")) { if (l.N(a) && l.End()) market.DeleteOrderBook((uint32_t)a); return; }
        if (l.Word("order")) { if (l.N(a) && l.End()) market.DeleteOrder(a); return; }
        return;
    }

    if (l.Word("reduce")) { if (l.Word("order") && l.N(a) && l.N(b) && l.End()) market.ReduceOrder(a, b); return; }
    if (l.Word("modify")) { if (l.Word("order") && l.N(a) && l.N(b) && l.N(c) && l.End()) market.ModifyOrder(a, b, c); return; }
    if (l.Word("mitigate")) { if (l.Word("order") && l.N(a) && l.N(b) && l.N(c) && l.End()) market.MitigateOrder(a, b, c); return; }
    if (l.Word("replace")) { if (l.Word("order") && l.N(a) && l.N(b) && l.N(c) && l.N(d) && l.End()) market.ReplaceOrder(a, b, c, d); return; }
    if (l.Word("execute"))
    {
        if (l.Word("order") && l.N(a) && l.N(b) && l.N(c) && l.End())
        {
            if (b == 0)
                market.ExecuteOrder(a, c);
            else
                market.ExecuteOrder(a, b, c);
        }
        return;
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    MarketHandler handler;
    MarketManager market(handler);

    std::string_view in((const char*)data, size);
    size_t start = 0;
    while (start <= in.size())
    {
        size_t nl = in.find('\n', start);
        if (nl == std::string_view::npos) nl = in.size();
        std::string_view line = in.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        Run(market, line);
        start = nl + 1;
    }
    return 0;
}
