// g++ -std=c++20 -Iforever/src forever/tools/test_ext_remote_errand.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
// The shopping trip's state machine (host/ext/TbExtRemoteErrandPure.h): every way a trip ends, and what it may spend.
#include "host/ext/TbExtRemoteErrandPure.h"

#include <cstdio>

using namespace TortoiseBots::ext::errand;
using TortoiseBots::ext::remote::Words;

static int checks = 0;
static int failed = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static constexpr std::uint64_t kMax = 600000;

static Observation At(std::uint64_t ms, float distance)
{
    Observation out;
    out.nowMs = ms;
    out.distance = distance;
    return out;
}

static void Orders()
{
    Order order = Parse(Words("errand 159 20 500"), 1);
    CHECK(order.op == Order::Op::Start && order.item == 159 && order.count == 20 && order.maxCopper == 500);
    CHECK(Parse(Words("errand cancel"), 1).op == Order::Op::Cancel);
    CHECK(Parse(Words("errand status"), 1).op == Order::Op::Status);
    CHECK(Parse(Words("errand"), 1).op == Order::Op::Invalid);
    CHECK(Parse(Words("errand 159 20"), 1).op == Order::Op::Invalid);
    CHECK(Parse(Words("errand 159 0 500"), 1).op == Order::Op::Invalid);
    CHECK(Parse(Words("errand 159 256 500"), 1).op == Order::Op::Invalid);
    CHECK(Parse(Words("errand 159 20 0"), 1).op == Order::Op::Invalid);
    CHECK(Parse(Words("errand 159 20 500 x"), 1).op == Order::Op::Invalid);
}

static void RoundTrip()
{
    Trip trip = Begin(1000);
    CHECK(Advance(trip, At(2000, 100.0f), kMax) == Step::Walk);
    Observation there = At(3000, 2.0f);
    there.atGoal = true;
    CHECK(Advance(trip, there, kMax) == Step::Buy);
    Visited(trip, Outcome::Bought, 3000);
    CHECK(trip.phase == Phase::ToHome && trip.outcome == Outcome::Bought && !trip.ended);
    Visited(trip, Outcome::OutOfStock, 3000);        // a second visit cannot happen
    CHECK(trip.outcome == Outcome::Bought);
    CHECK(Advance(trip, At(4000, 100.0f), kMax) == Step::Walk);
    Observation home = At(5000, 1.0f);
    home.atGoal = true;
    CHECK(Advance(trip, home, kMax) == Step::End && trip.ended && trip.outcome == Outcome::Bought);
    CHECK(Advance(trip, there, kMax) == Step::End);  // an ended trip never buys
}

static void FailedVisitWalksHome()
{
    Trip trip = Begin(0);
    Visited(trip, Outcome::PriceAboveCap, 10);
    CHECK(Advance(trip, At(20, 50.0f), kMax) == Step::Walk);
    Observation home = At(30, 1.0f);
    home.atGoal = true;
    CHECK(Advance(trip, home, kMax) == Step::End && trip.outcome == Outcome::PriceAboveCap);
}

template <class Change>
static Outcome EndOf(Change change, Step expected = Step::End)
{
    Trip trip = Begin(0);
    Observation now = At(1000, 50.0f);
    change(now);
    CHECK(Advance(trip, now, kMax) == expected);
    return trip.outcome;
}

static void Stops()
{
    CHECK(EndOf([](Observation& o) { o.enabled = false; }) == Outcome::SwitchedOff);
    CHECK(EndOf([](Observation& o) { o.ownerHere = false; }) == Outcome::OwnerGone);
    CHECK(EndOf([](Observation& o) { o.alive = false; }) == Outcome::Dead);
    CHECK(EndOf([](Observation& o) { o.inCombat = true; }) == Outcome::Combat);
    CHECK(EndOf([](Observation& o) { o.sameMap = false; }) == Outcome::MapChanged);
    CHECK(EndOf([](Observation& o) { o.teleporting = true; }) == Outcome::MapChanged);
    CHECK(EndOf([](Observation& o) { o.movedYd = 61.0f; }) == Outcome::MapChanged);
    CHECK(EndOf([](Observation& o) { o.movedYd = 30.0f; }, Step::Walk) == Outcome::Running);
    CHECK(EndOf([](Observation& o) { o.takenByOrder = true; }) == Outcome::PlayerOrder);
    CHECK(EndOf([](Observation& o) { o.pathOk = false; }) == Outcome::Unreachable);
    CHECK(EndOf([](Observation& o) { o.nowMs = kMax; }) == Outcome::Timeout);
    // A bot that reached the vendor in combat fights first: nothing is bought.
    CHECK(EndOf([](Observation& o) { o.atGoal = true; o.inCombat = true; }) == Outcome::Combat);
    // Time is up at the counter: nothing is bought either.
    CHECK(EndOf([](Observation& o) { o.atGoal = true; o.nowMs = kMax; }) == Outcome::Timeout);

    Trip trip = Begin(0);
    CHECK(Finish(trip, Outcome::Cancelled) == Step::End && trip.outcome == Outcome::Cancelled);
    trip = Begin(0);
    Visited(trip, Outcome::Bought, 1);
    Finish(trip, Outcome::Combat);                    // the goods are in the bags whatever cut the walk home short
    CHECK(trip.outcome == Outcome::Bought && trip.ended);
}

static void Stall()
{
    Trip trip = Begin(0);
    CHECK(Advance(trip, At(1000, 100.0f), kMax) == Step::Walk);
    CHECK(Advance(trip, At(1000 + kStallMs - 1, 99.0f), kMax) == Step::Walk);
    CHECK(Advance(trip, At(1000 + kStallMs, 99.0f), kMax) == Step::End && trip.outcome == Outcome::Unreachable);

    trip = Begin(0);
    for (std::uint64_t i = 1; i <= 60; ++i)           // steady progress never stalls
        CHECK(Advance(trip, At(i * 1000, 400.0f - float(i) * 6.0f), kMax) == Step::Walk);
}

static void Sizes()
{
    Offer water{ 125, 5, false, 0 };
    Purchase p = Size(water, 20, 500, 100000);
    CHECK(p.outcome == Outcome::Bought && p.count == 20 && p.price == 500);
    p = Size(water, 20, 499, 100000);                 // the cap buys fewer, never dearer
    CHECK(p.outcome == Outcome::Bought && p.count == 15 && p.price == 375);
    p = Size(water, 23, 5000, 100000);                // never more than asked for
    CHECK(p.count == 20);
    p = Size(water, 20, 124, 100000);
    CHECK(p.outcome == Outcome::PriceAboveCap && p.count == 0);
    p = Size(water, 20, 500, 130);
    CHECK(p.outcome == Outcome::Bought && p.count == 5);
    p = Size(water, 20, 500, 124);
    CHECK(p.outcome == Outcome::NoMoney && p.count == 0);
    p = Size(water, 4, 500, 100000);                  // less than the smallest bundle
    CHECK(p.outcome == Outcome::Refused && p.count == 0);
    Offer rare{ 100, 1, true, 2 };
    p = Size(rare, 5, 1000, 1000);
    CHECK(p.count == 2 && p.price == 200);
    rare.stock = 0;
    CHECK(Size(rare, 5, 1000, 1000).outcome == Outcome::OutOfStock);
}

static void Routes()
{
    CHECK(RouteLeadsOn(true, false, false, false, 100.0f, 0.0f));
    CHECK(RouteLeadsOn(true, false, false, true, 300.0f, 120.0f));   // a long way is followed in parts
    CHECK(!RouteLeadsOn(true, false, false, true, 300.0f, 299.0f));
    CHECK(!RouteLeadsOn(false, false, false, false, 100.0f, 0.0f));
    CHECK(!RouteLeadsOn(true, true, false, false, 100.0f, 0.0f));
    CHECK(!RouteLeadsOn(true, false, true, false, 100.0f, 0.0f));
}

static void PartyLines()
{
    CHECK(IsPartyOrder("follow", "anna") && IsPartyOrder("  stay here", "anna") && IsPartyOrder("anna come", "anna"));
    CHECK(!IsPartyOrder("", "anna") && !IsPartyOrder("hello all", "anna") && !IsPartyOrder("bert come", "anna"));
    CHECK(!IsPartyOrder("following you", "anna"));
}

int main()
{
    Orders();
    RoundTrip();
    FailedVisitWalksHome();
    Stops();
    Stall();
    Sizes();
    Routes();
    PartyLines();
    for (int i = 0; i <= int(Outcome::SwitchedOff); ++i)
        CHECK(CodeOf(Outcome(i))[0] != 0);
    std::printf("%s: %d checks, %d failed\n", failed ? "FAILED" : "OK", checks, failed);
    return failed != 0;
}
