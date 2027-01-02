#include "../src/core/db_resolver.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace bopcore::v2;

int main() {
    DbResolver r;
    bool opened = r.open("dist/core.sqlite");
    assert(opened && "Failed to open dist/core.sqlite (expected user_version=2)");

    // 1. Exact MPN lookup & look-alike isolation (Spec §3 #1, §12)
    assert(r.findVariantByMpn("IRFZ44NPbF").has_value());
    assert(!r.findVariantByMpn("IRFZ44NS").has_value());
    assert(!r.findVariantByMpn("1N4148W").has_value());
    assert(r.findVariantByMpn("1N4148-TAP").has_value());
    std::printf("[PASS] Exact MPN lookup & look-alike isolation verified.\n");

    // 2. Spec §5 check() rules: unknown is never a pass; tier 0/1 never Ok
    {
        Limit missing;
        missing.lookup = Lookup::NotResearched;
        assert(check(1.0, missing) == Verdict::NotChecked);

        Limit outOfRange;
        outOfRange.lookup = Lookup::OutOfRange;
        outOfRange.max = 10.0;
        outOfRange.tier = 3;
        assert(check(1.0, outOfRange) == Verdict::NotChecked);

        Limit tier1;
        tier1.lookup = Lookup::Found;
        tier1.max = 5.0;
        tier1.tier = 1;
        assert(check(1.0, tier1) == Verdict::NotChecked); // Cannot clear a check!
        assert(check(6.0, tier1) == Verdict::Violated);   // Can warn/fail!

        Limit tier2;
        tier2.lookup = Lookup::Found;
        tier2.max = 5.0;
        tier2.tier = 2;
        assert(check(1.0, tier2) == Verdict::Ok);
        assert(check(6.0, tier2) == Verdict::Violated);

        Limit conflict;
        conflict.lookup = Lookup::Conflict;
        conflict.max = 2.4;
        conflict.tier = 2;
        assert(check(3.0, conflict) == Verdict::Violated);
        assert(check(1.0, conflict) == Verdict::Ok);
        std::printf("[PASS] Resolver check() three-state rules verified.\n");
    }

    // 3. Free-air allowed power: IRFZ44N (Tjmax=175 C, RthJA=62 K/W, Tamb=25 C) -> ~2.419 W
    {
        auto pFree = allowedPowerFreeAir(175.0, 25.0, 62.0);
        assert(pFree.has_value());
        assert(std::abs(*pFree - (150.0 / 62.0)) < 1e-6);
        assert(10.0 > *pFree); // 10 W unheatsinked MUST be flagged immediately!

        // Property test: higher ambient never raises allowed power
        auto pHot = allowedPowerFreeAir(175.0, 50.0, 62.0);
        assert(pHot.has_value() && *pHot <= *pFree);

        // Property test: more dissipation never lowers steady Tj
        auto tj1 = steadyJunctionTemp(25.0, 1.0, 62.0);
        auto tj2 = steadyJunctionTemp(25.0, 2.0, 62.0);
        assert(tj1.has_value() && tj2.has_value() && *tj2 >= *tj1);

        // Missing RthJA returns nullopt (never invents 120 K/W!)
        assert(!allowedPowerFreeAir(175.0, 25.0, std::nullopt).has_value());

        // Heatsink path: RthJC + RthCS + RthSA
        auto pHs = allowedPowerHeatsink(175.0, 25.0, 1.5, 0.5, 5.0);
        assert(pHs.has_value() && *pHs > *pFree);
        std::printf("[PASS] Free-air/heatsink thermal math & property tests verified (Pfree=%.2f W).\n", *pFree);
    }

    // 4. Real facts loaded from dist/core.sqlite & zero conflicts
    {
        auto v = r.findVariantByMpn("IRFZ44NPbF");
        auto facts = r.getAllFactsForVariant(v->variantId);
        assert(!facts.empty());
        assert(r.conflictCount() == 0);
        // Querying an unresearched quantity returns NotResearched
        Limit unk = r.resolve(v->variantId, "nonexistent_qty", RatingClass::AbsMax);
        assert(unk.lookup == Lookup::NotResearched);
        assert(check(0.0, unk) == Verdict::NotChecked);
        std::printf("[PASS] dist/core.sqlite integration verified (%zu facts for IRFZ44NPbF, 0 conflicts).\n", facts.size());
    }

    std::printf("ALL C++ V2 RESOLVER TESTS PASSED!\n");
    return 0;
}

