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

#include <string>
#include <utility>

#include "core/utils/log.h"

using namespace allpix;

MappedPropagationModule::MappedPropagationModule(Configuration& config,
                                                 Messenger* messenger,
                                                 std::shared_ptr<Detector> detector)
    : Module(config, detector), detector_(std::move(detector)), messenger_(messenger) {

    // Enable multithreading
    allow_multithreading();

    // Initialize charge propagation mapping table:
    mapping_table_.setModel(detector_->getModel());

    // Messages: register for deposited charge messages
    messenger_->bindSingle<DepositedChargeMessage>(this, MsgFlags::REQUIRED);
}

void MappedPropagationModule::initialize() {
    // Check for loaded fields and warn about their futility:
    if(detector_->hasElectricField()) {
        LOG(WARNING) << "The electric field configured for this detector is not used by this module.";
    }

    if(detector_->hasDopingProfile()) {
        LOG(WARNING) << "The doping profile configured for this detector is not used by this module.";
    }

    // Set mapping depth to full sensor:
    auto model = detector_->getModel();
    auto mapping_depth = config_.get<double>("mapping_depth", model->getSensorSize().z());
    if(mapping_depth - model->getSensorSize().z() > 1e-9) {
        throw InvalidValueError(config_, "mapping_depth", "mapping depth can not be larger than the sensor thickness");
    }

    // Calculate thickness domain
    auto sensor_max_z = model->getSensorCenter().z() + model->getSensorSize().z() / 2.0;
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
}

void MappedPropagationModule::run(Event* event) {
    auto deposits_message = messenger_->fetchMessage<DepositedChargeMessage>(this, event);

    // Find corresponding pixels for all deposited charges
    LOG(TRACE) << "Transferring charges to pixels";
    unsigned int transferred_charges_count = 0;
    std::map<Pixel::Index, std::vector<const DepositedCharge*>> pixel_map;

    // Loop over all deposits for propagation
    for(const auto& deposit : deposits_message->getData()) {

        // fetch type and initial position
        const auto type = deposit.getType();
        const auto initial_position = deposit.getLocalPosition();

        // Get target map for the position:
        const auto target_map = mapping_table_.get(initial_position);

        // Calculate which pixel:
        Pixel::Index pixel_index;
        LOG(TRACE) << "Set of " << deposit.getCharge() << " deposited charges at "
                   << Units::display(initial_position, {"mm", "um"}) << " brought to pixel " << pixel_index;

        // Add the pixel the list of hit pixels
        pixel_map[pixel_index].emplace_back(&deposit);
    }

    // Create pixel charges
    LOG(TRACE) << "Combining charges at same pixel";
    std::vector<PixelCharge> pixel_charges;
    for(auto& pixel_index_charge : pixel_map) {
        long charge = 0;
        for(auto& deposit : pixel_index_charge.second) {
            charge += deposit->getSign() * deposit->getCharge();
        }

        // Get pixel object from detector
        auto pixel = detector_->getPixel(pixel_index_charge.first.x(), pixel_index_charge.first.y());

        // FIXME this bears no reference to the originating charges
        pixel_charges.emplace_back(pixel, charge);
        LOG(DEBUG) << "Set of " << charge << " charges combined at " << pixel.getIndex();
    }

    // Writing summary and update statistics
    LOG(INFO) << "Transferred " << transferred_charges_count << " charges to " << pixel_map.size() << " pixels";
    total_transferred_charges_ += transferred_charges_count;

    // Dispatch message of pixel charges
    auto pixel_message = std::make_shared<PixelChargeMessage>(pixel_charges, detector_);
    messenger_->dispatchMessage(this, pixel_message, event);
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

        // Check maximum/minimum values of the probability map:
        auto elements = std::minmax_element(field_data.getData()->begin(), field_data.getData()->end());
        if(*elements.first < 0 || *elements.second > 1) {
            throw InvalidValueError(config_,
                                    "file_name",
                                    "Invalid probability values for charge carrier destination mapping, found " +
                                        std::to_string(*elements.first) + " < p < " + std::to_string(*elements.second) +
                                        ", expected 0 < p < 1");
        }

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
