#include "clob.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>
#include <vector>

using namespace clob;

// A slow arrival-ordered vector provides an independent reference model.
void check_book(const order_book& book, const std::vector<Order>& model) {
    for (Side side : {Side::BUY, Side::SELL}) {
        const Order* best = nullptr;
        for (const auto& order : model) {
            if (order.side != side) {
                continue;
            }
            if (!best || (side == Side::BUY ? order.price > best->price
                                           : order.price < best->price)) {
                best = &order;
            }
        }

        auto actual = book.best_order(side);
        assert((actual == nullptr) == (best == nullptr));
        auto price = side == Side::BUY ? book.best_bid() : book.best_ask();
        assert(price.has_value() == (best != nullptr));
        if (best) {
            assert(*price == best->price);
            assert(actual->id == best->id);
            assert(actual->price == best->price);
            assert(actual->size == best->size);
            assert(actual->side == best->side);
        }

        for (Price price_level = 99; price_level <= 116; ++price_level) {
            Quantity quantity = 0;
            for (const auto& order : model) {
                if (order.side == side && order.price == price_level) {
                    quantity += order.size;
                }
            }
            assert(book.level_depth(side, price_level) == quantity);
        }
    }
}

void run_sequence(unsigned seed) {
    std::mt19937 random(seed);
    order_book book;
    std::vector<Order> model;
    OrderId next_id = 1;

    for (int step = 0; step < 5000; ++step) {
        unsigned action = random() % 5;
        if (model.empty() || action < 2) {
            Order order{100 + static_cast<Price>(random() % 16), next_id++,
                        1 + static_cast<Quantity>(random() % 100),
                        random() % 2 == 0 ? Side::BUY : Side::SELL};
            book.add_order(order);
            model.push_back(order);
        } else {
            auto order = model.begin() + random() % model.size();
            if (action == 2) {
                bool cancelled = book.cancel_order(order->id);
                assert(cancelled);
                model.erase(order);
            } else {
                Quantity quantity = action == 3 ? order->size
                    : 1 + static_cast<Quantity>(random() % order->size);
                book.consume_order(order->id, quantity);
                order->size -= quantity;
                if (order->size == 0) {
                    model.erase(order);
                }
            }
        }
        assert(!book.cancel_order(next_id + 100));
        check_book(book, model);
    }

    // Drain in FIFO order, checking every intermediate state and removed ID.
    while (!model.empty()) {
        auto order = model.front();
        book.consume_order(order.id, order.size);
        model.erase(model.begin());
        assert(!book.cancel_order(order.id));
        check_book(book, model);
    }
}

int main() {
    for (unsigned seed : {7, 42, 2026}) {
        run_sequence(seed);
    }
    std::cout << "Reference-model checks passed for 3 seeds, 15000 operations plus drains.\n";
}
