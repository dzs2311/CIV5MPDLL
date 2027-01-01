#pragma once
#include "../../units/srv_units_seed.h"
#include <memory>

namespace river_placement {
// Predict the stock formation slot, never a GPU instance number. This probe
// doesn't own the native combat clock, so combat removals invalidate predictions.
class ArtProbe {
    std::unique_ptr<srvunits::SeedAllocator> slots;
    uint32_t generation = 0;
    bool uncertain = false;
    void reset(uint32_t gen) {
        slots.reset(new srvunits::SeedAllocator({}, {}));
        generation = gen;
        uncertain = false;
    }
public:
    void consume(const SrvFeed::Batch& batch, const std::vector<SrvFeed::UnitRecord>& rows,
                 uint32_t gen, double seconds) {
        using namespace SrvFeed;
        if(!slots) reset(0);
        if(gen!=batch.unitTableGen) { reset(gen); uncertain=true; return; }
        if(gen!=generation) {
            bool sawLoad=false;
            for(const auto& e: batch.events)
                if(e.kind==kLoadBegin && static_cast<uint32_t>(e.a[0])==gen) sawLoad=true;
            if(!sawLoad || gen!=generation+1) { reset(gen); uncertain=true; }
            generation=gen;
        }
        for(const auto& e: batch.events) {
            if(e.kind==kLoadBegin) {
                if(static_cast<uint32_t>(e.a[0])!=gen) { uncertain=true; continue; }
                slots->Apply(e,seconds,rows);
                // Loading frees the live entries but can preserve the previous
                // free list. These slots are estimates until compared in game.
                continue;
            }
            if(e.kind==kOverflow || e.kind==kUnitDestroyedInCombat) uncertain=true;
            slots->Apply(e,seconds,rows);
        }
        slots->Advance(seconds);
        auto counters=slots->Counters();
        if(slots->OutOfStep() || counters.knownCreation || counters.unknownRemoval)
            uncertain=true;
    }
    bool lookup(const SrvFeed::UnitRecord& u, uint32_t gen, uint32_t& index) const {
        return slots && gen==generation && slots->SeedOf({u.owner,u.id},index);
    }
    bool uncertainOrder() const { return !slots || uncertain; }
};
}
