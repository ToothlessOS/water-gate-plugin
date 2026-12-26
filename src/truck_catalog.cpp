#include "truck_catalog.h"

#include <cmath>

namespace watergate {
namespace {

constexpr double kDegToRad = 0.017453292519943295769236907684886;

constexpr std::array<TruckModelInfo, kTruckModelCount> kTruckModels = {{
    {
        TruckModel::SmallFireTruck,
        "small",
        "fire_truck_small_1.obj",
        "fire_truck_small_2.obj",
        0.25f,
        0.0f,
        2.70f,
        7.19f,
    },
    {
        TruckModel::Striker4x4,
        "striker_4x4",
        "striker_4x4_1.obj",
        "striker_4x4_2.obj",
        5.0173f,
        -0.01575f,
        3.57945f,
        11.07f,
    },
    {
        TruckModel::Striker6x6,
        "striker_6x6",
        "striker_6x6_1.obj",
        "striker_6x6_2.obj",
        5.0173f,
        -0.01575f,
        3.57945f,
        12.30f,
    },
    {
        TruckModel::Striker8x8,
        "striker_8x8",
        "striker_8x8_1.obj",
        "striker_8x8_2.obj",
        6.6173f,
        -0.01575f,
        3.57945f,
        13.90f,
    },
}};

}  // namespace

const std::array<TruckModelInfo, kTruckModelCount>& truck_model_catalog() {
    return kTruckModels;
}

int truck_model_index(TruckModel model) {
    const int index = static_cast<int>(model);
    return index >= 0 && index < kTruckModelCount ? index : 0;
}

const TruckModelInfo& truck_model_info(TruckModel model) {
    return kTruckModels[static_cast<std::size_t>(truck_model_index(model))];
}

bool parse_truck_model(std::string_view value, TruckModel& out_model) {
    for (const TruckModelInfo& info : kTruckModels) {
        if (value == info.key) {
            out_model = info.model;
            return true;
        }
    }
    return false;
}

TruckNozzleOffset truck_nozzle_offset(const TruckModelInfo& info, double heading_deg) {
    const double heading = heading_deg * kDegToRad;
    const double forward = static_cast<double>(info.nozzle_forward_m);
    const double lateral = static_cast<double>(info.nozzle_lateral_m);
    return TruckNozzleOffset{
        forward * std::sin(heading) + lateral * std::cos(heading),
        -forward * std::cos(heading) + lateral * std::sin(heading),
    };
}

}  // namespace watergate
