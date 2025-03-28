/**
 * @file
 * @brief Definition of MappedPropagation module
 *
 * @copyright Copyright (c) 2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include <string>

#include "core/config/Configuration.hpp"
#include "core/geometry/DetectorField.hpp"
#include "core/geometry/DetectorModel.hpp"
#include "core/messenger/Messenger.hpp"
#include "core/module/Event.hpp"
#include "core/module/Module.hpp"
#include "tools/field_parser.h"

#include "objects/DepositedCharge.hpp"
#include "objects/PixelCharge.hpp"

namespace allpix {
    /**
     * @ingroup Modules
     * @brief Module which assigns deposited charge carriers to a front-end channel using a pre-calculated mapping table
     */
    class MappedPropagationModule : public Module {
    public:
        /**
         * @brief Constructor for MappedPropagation
         *
         * @param config Configuration object for this module as retrieved from the steering file
         * @param messenger Pointer to the messenger object to allow binding to messages on the bus
         * @param detector Pointer to the detector for this module instance
         */
        MappedPropagationModule(Configuration& config, Messenger* messenger, std::shared_ptr<Detector> detector);

        /**
         * @brief Initialization method of the mapped propagation
         *
         * This method reads in the lookup table containing the mapping from sensor voxels to the pixel matrix which will be
         * applied throughout thesimulation
         */
        void initialize() override;

        /**
         * @brief Run method of the modulemodule_outputs: ["PixelCharge"]
         */
        void run(Event* event) override;

    private:
        // Pointers to the central geometry manager and the messenger for interaction with the framework core:
        std::shared_ptr<Detector> detector_;
        std::shared_ptr<DetectorModel> model_;

        Messenger* messenger_;

        /**
         * @brief Read field from a file in init or apf format
         * @return Data of the field read from file
         */
        FieldData<double> read_field();
        static FieldParser<double> field_parser_;

        // Mapping table of a 5x5 pixel grid
        DetectorField<FieldTable, 25> mapping_table_;

        // Configuration
        unsigned int charge_per_step_{};
        unsigned int max_charge_groups_{};
        CarrierType propagate_type_;

        // Statistical information
        std::atomic<unsigned int> total_transferred_charges_{};
    };
} // namespace allpix
