#include <pybind11/pybind11.h>
#include <pybind11/numpy.h>
#include <hft/matcher/order_book.hpp>

using namespace std;

namespace py = pybind11;
using namespace hft::core;

// Expose internal L2 stats
struct L2Level {
    uint32_t price_index;
    uint32_t total_volume;
    uint32_t order_count;
};

class OrderBookPyWrapper {
public:
    OrderBookPyWrapper() {}

    void insert_order(uint64_t id, uint32_t client_id, uint32_t px, uint32_t qty, int side_int) {
        Order* o = allocator_.allocate();
        o->order_id = id;
        o->client_id = client_id;
        o->price_index = px;
        o->quantity = qty;
        o->side = (side_int == 0) ? Side::BUY : Side::SELL;
        book_.insert(o);
    }

    void cancel_order(uint64_t id) {
        Order* o = book_.get_order(id);
        if (o) {
            book_.cancel(o);
            allocator_.deallocate(o);
        }
    }

    // Zero-allocation memoryview export of L2 data directly into NumPy arrays
    py::array_t<L2Level> get_l2_snapshot(int depth) {
        auto result = py::array_t<L2Level>(depth * 2);
        py::buffer_info buf_info = result.request();
        L2Level* ptr = static_cast<L2Level*>(buf_info.ptr);

        // Fetch Bids
        int count = 0;
        uint32_t current_bid = book_.bids().get_best_price();
        while (count < depth && current_bid > 0) {
            auto stats = book_.bids().get_level_stats(current_bid);
            if (stats.total_volume > 0) {
                ptr[count] = {current_bid, static_cast<uint32_t>(stats.total_volume), stats.order_count};
                count++;
            }
            current_bid--;
        }
        while (count < depth) {
            ptr[count] = {0, 0, 0};
            count++;
        }

        // Fetch Asks
        count = 0;
        uint32_t current_ask = book_.asks().get_best_price();
        while (count < depth && current_ask < ProductionTraits::MaxPriceLevels) {
            auto stats = book_.asks().get_level_stats(current_ask);
            if (stats.total_volume > 0) {
                ptr[depth + count] = {current_ask, static_cast<uint32_t>(stats.total_volume), stats.order_count};
                count++;
            }
            current_ask++;
        }
        while (count < depth) {
            ptr[depth + count] = {0, 0, 0};
            count++;
        }

        return result;
    }

private:
    OrderBook book_;
    SlabAllocator<Order, 1000000> allocator_;
};

PYBIND11_MODULE(hft_core, m) {
    m.doc() = "Zero-overhead Pybind11 HFT Engine Bindings";

    PYBIND11_NUMPY_DTYPE(L2Level, price_index, total_volume, order_count);

    py::class_<OrderBookPyWrapper>(m, "OrderBook")
        .def(py::init<>())
        .def("insert", &OrderBookPyWrapper::insert_order, "Insert an order",
             py::arg("id"), py::arg("client_id"), py::arg("px"), py::arg("qty"), py::arg("side"))
        .def("cancel", &OrderBookPyWrapper::cancel_order, "Cancel an order",
             py::arg("id"))
        .def("get_l2_snapshot", &OrderBookPyWrapper::get_l2_snapshot, "Get a zero-copy memoryview of the top N levels",
             py::arg("depth"));
}
