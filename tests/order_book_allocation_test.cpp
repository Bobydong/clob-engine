#include "clob.hpp"

#include <cassert>
#include <cstdlib>
#include <new>

namespace {
// Fail each allocation made by insertion in turn, then allow normal allocation.
int allocations_before_failure = -1;
}

void* operator new(std::size_t size) {
    if (allocations_before_failure == 0) {
        allocations_before_failure = -1;
        throw std::bad_alloc();
    }
    if (allocations_before_failure > 0) {
        --allocations_before_failure;
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

int main() {
    using namespace clob;
    for (Side side : {Side::BUY, Side::SELL}) {
        // Empty book, existing level, and new level in a populated book.
        for (int scenario = 0; scenario < 3; ++scenario) {
            int failures = 0;
            bool completed = false;
            for (int allocation = 0; allocation < 32; ++allocation) {
                order_book book;
                if (scenario != 0) {
                    book.add_order({100, 1, 5, side});
                }
                const Price price = scenario == 2 ? 101 : 100;
                bool failed = false;
                allocations_before_failure = allocation;
                try {
                    book.add_order({price, 2, 3, side});
                } catch (const std::bad_alloc&) {
                    failed = true;
                }
                allocations_before_failure = -1;
                if (!failed) {
                    completed = true;
                    assert(book.contains(2));
                    break;
                }
                ++failures;
                assert(!book.contains(2));
                assert(!book.cancel_order(2));
                assert(book.level_depth(side, 100) == (scenario == 0 ? 0 : 5));
                assert(book.level_depth(side, 101) == 0);
                const auto* best = book.best_order(side);
                if (scenario == 0) {
                    assert(best == nullptr);
                } else {
                    assert(best && best->id == 1 && best->size == 5);
                    assert(book.contains(1));
                }
                // The failed ID/level can be inserted normally on retry.
                book.add_order({price, 2, 3, side});
                assert(book.contains(2));
                assert(book.cancel_order(2));
                assert(book.level_depth(side, 100) == (scenario == 0 ? 0 : 5));
            }
            assert(completed && failures >= 2);
        }
    }
}
