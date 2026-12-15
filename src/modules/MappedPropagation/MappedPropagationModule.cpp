/**
 * @file
 * @brief Implementation of MappedPropagation module
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "MappedPropagationModule.hpp"

#include <algorithm>
#include <ranges>
#include <string>
#include <utility>

#include "core/log/log.h"
#include "core/utils/distributions.h"

using namespace allpix;

MappedPropagationModule::MappedPropagationModule(Configuration& config,
                                                 Messenger* messenger,
                                                 std::shared_ptr<Detector> detector)
    : Module(config, detector), detector_(std::move(detector)), messenger_(messenger) {

    // Enable multithreading
    allow_multithreading();

    // Initialize charge propagation mapping table:
    model_ = detector_->getModel();
    mapping_table_.setModel(model_);

    // Messages: register for deposited charge messages
    messenger_->bindSingle<DepositedChargeMessage>(this, MsgFlags::REQUIRED);

    config_.setDefault<unsigned int>("charge_per_step", 10);
    config_.setDefault<unsigned int>("max_charge_groups", 1000);

    charge_per_step_ = config_.get<unsigned int>("charge_per_step");
    max_charge_groups_ = config_.get<unsigned int>("max_charge_groups");

    // Set default for charge carrier propagation:
    config_.setDefault<bool>("propagate_holes", false);
    if(config_.get<bool>("propagate_holes")) {
        propagate_type_ = CarrierType::HOLE;
        LOG(INFO) << "Holes are chosen for propagation. Electrons are therefore not propagated.";
    } else {
        propagate_type_ = CarrierType::ELECTRON;
    }
}

void MappedPropagationModule::initialize() {
    // Check for loaded fields and warn about their futility:
    if(detector_->hasElectricField()) {
        LOG(WARNING) << "The electric field configured for this detector is not used by this module.";
    }

    if(detector_->hasDopingProfile()) {
        LOG(WARNING) << "The doping profile configured for this detector is not used by this module.";
    }

    // Set mapping depth to full sensor as default:
    auto model = detector_->getModel();
    auto mapping_depth = config_.get<double>("mapping_depth", model->getSensorSize().z());
    if(mapping_depth - model->getSensorSize().z() > 1e-9) {
        throw InvalidValueError(config_, "mapping_depth", "mapping depth can not be larger than the sensor thickness");
    }

    // Calculate thickness domain
    auto sensor_max_z = model->getSensorCenter().z() + (model->getSensorSize().z() / 2.0);
    auto thickness_domain = std::make_pair(sensor_max_z - mapping_depth, sensor_max_z);

    // Read field mapping from configuration
    auto field_mapping = config_.get<FieldMapping>("field_mapping");
    LOG(DEBUG) << "Charge propagation mapping table maps to " << magic_enum::enum_name(field_mapping);
    auto field_data = read_field();

    // By default, set field scale from physical extent read from field file:
    std::array<double, 2> field_scale{{1.0, 1.0}};
    // Read the field scales from the configuration if the key is set:
    if(config_.has("field_scale")) {
        auto scales = config_.get<ROOT::Math::XYVector>("field_scale", {1.0, 1.0});
        // FIXME Add sanity checks for scales here
        LOG(DEBUG) << "Charge propagation mapping table will be scaled with factors " << scales;
        field_scale = {{scales.x(), scales.y()}};
    }

    // Get the field offset in fractions of the field size, default is 0.0x0.0, i.e. no offset
    auto offset = config_.get<ROOT::Math::XYVector>("field_offset", {0.0, 0.0});
    if(offset.x() > 1.0 || offset.y() > 1.0) {
        throw InvalidValueError(
            config_,
            "field_offset",
            "shifting charge propagation mapping table by more than one pixel (offset > 1.0) is not allowed");
    }
    if(offset.x() < 0.0 || offset.y() < 0.0) {
        throw InvalidValueError(
            config_, "field_offset", "offsets for the charge propagation mapping table have to be positive");
    }
    LOG(DEBUG) << "Charge propagation mapping table has offset of " << offset << " fractions of the field size";

    mapping_table_.setGrid(field_data.getData(),
                           field_data.getDimensions(),
                           field_data.getSize(),
                           field_mapping,
                           field_scale,
                           {{offset.x(), offset.y()}},
                           thickness_domain);
    // Read normalization factor for the individual bins:
    normalization_factor_ = field_data.getNorm();
    LOG(INFO) << "Using probability table normalization factor of " << normalization_factor_;
}

void MappedPropagationModule::run(Event* event) {
    auto deposits_message = messenger_->fetchMessage<DepositedChargeMessage>(this, event);

    // Create vector of propagated charges to output
    std::vector<PropagatedCharge> propagated_charges;

    const allpix::uniform_real_distribution<double> uniform_distribution(0, 1);

    // Loop over all deposits for propagation
    for(const auto& deposit : deposits_message->getData()) {

        // Selection of charge carrier:
        if(deposit.getType() != propagate_type_) {
            continue;
        }

        // Fetch type, initial position and pixel index:
        const auto position = deposit.getLocalPosition();
        const auto [xpixel, ypixel] = model_->getPixelIndex(position);

        // Get target map for the position and build cumulative probability array:
        double cumulative_probability = 0;
        auto map = mapping_table_.get(position);

        // If the sum of probabilities is zero, these charge carriers are lost and not propagated:
        if(std::reduce(map.begin(), map.end(), 0.0) < std::numeric_limits<double>::epsilon()) {
            LOG(DEBUG) << "Skipping set of charge carriers (" << deposit.getType() << ") on "
                       << Units::display(position, {"mm", "um"}) << " because their cumulative probability is zero";
            continue;
        }

        std::ranges::for_each(map, [&](auto& elem) noexcept {
            elem += cumulative_probability;
            cumulative_probability = elem;
            elem /= normalization_factor_;
        });

        // Loop over all charges in the deposit
        unsigned int charges_remaining = deposit.getCharge();
        LOG(DEBUG) << "Set of charge carriers (" << deposit.getType() << ") on " << Units::display(position, {"mm", "um"});

        auto charge_per_step = charge_per_step_;
        if(max_charge_groups_ > 0 && deposit.getCharge() / charge_per_step > max_charge_groups_) {
            charge_per_step = static_cast<unsigned int>(ceil(static_cast<double>(deposit.getCharge()) / max_charge_groups_));
            LOG(INFO) << "Deposited charge: " << deposit.getCharge()
                      << ", which exceeds the maximum number of charge groups allowed. Increasing charge_per_step to "
                      << charge_per_step << " for this deposit.";
        }

        while(charges_remaining > 0) {
            // Define number of charges to be propagated and remove charges of this step from the total
            charge_per_step = std::min(charge_per_step, charges_remaining);
            charges_remaining -= charge_per_step;

            // Determine bin this charge group lands in:
            auto* bin = std::ranges::lower_bound(map, uniform_distribution(event->getRandomEngine()));
            if(bin == map.end()) {
                LOG(DEBUG) << "Skipping set of charge carriers (" << deposit.getType() << ") on "
                           << Units::display(position, {"mm", "um"}) << " because they have been lost on the way";

                continue;
            }

            // Ignore if out of pixel grid
            const auto [x, y] = map.getCoordinates(bin);
            if(!model_->isWithinMatrix(xpixel + x, ypixel + y)) {
                LOG(TRACE) << "Skipping set of " << charge_per_step << " propagated charges at "
                           << Units::display(position, {"mm", "um"}) << " because their assigned pixel (" << (xpixel + x)
                           << "," << (ypixel + y) << ") is outside the grid";
                continue;
            }
            LOG(TRACE) << "Assigning charge " << charge_per_step << " to pixel " << xpixel + x << "," << ypixel + y;

            // Locate propagated charges in the center of the pixel, 0.1um below the surface
            auto local_position =
                model_->getPixelCenter(xpixel + x, ypixel + y).SetZ(model_->getSensorSize().Z() / 2 - 0.0001);
            auto global_position = detector_->getGlobalPosition(local_position);
            // Create a new propagated charge and add it to the list
            propagated_charges.emplace_back(local_position,
                                            global_position,
                                            deposit.getType(),
                                            charge_per_step,
                                            deposit.getLocalTime(),
                                            deposit.getGlobalTime(),
                                            CarrierState::HALTED,
                                            &deposit);
        }
    }
    // Create a new message with propagated charges
    auto propagated_charge_message = std::make_shared<PropagatedChargeMessage>(std::move(propagated_charges), detector_);

    // Dispatch the message with propagated charges
    messenger_->dispatchMessage(this, std::move(propagated_charge_message), event);
}

/**
 * The field data read from files are shared between module instantiations using the static
 * FieldParser's getByFileName method.
 */
FieldParser<double> MappedPropagationModule::field_parser_(FieldQuantity::MAP);
FieldData<double> MappedPropagationModule::read_field() {

    try {
        LOG(TRACE) << "Fetching charge propagation mapping from mesh file";

        // Get field from file
        // FIXME getting warning about empty units for now
        auto field_data = field_parser_.getByFileName(config_.getPath("file_name", true));
        LOG(INFO) << "Set charge propagation mapping with " << field_data.getDimensions().at(0) << "x"
                  << field_data.getDimensions().at(1) << "x" << field_data.getDimensions().at(2) << " cells";

        // Return the field data
        return field_data;
    } catch(std::invalid_argument& e) {
        throw InvalidValueError(config_, "file_name", e.what());
    } catch(std::runtime_error& e) {
        throw InvalidValueError(config_, "file_name", e.what());
    } catch(std::bad_alloc& e) {
        throw InvalidValueError(config_, "file_name", "file too large");
    }
}
