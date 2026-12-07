/**
 * @file
 * @brief Implementation of object with set of particles at pixel - modified from PixelCharge by A. Steinhebel, ORNL, Dec 2026 with input from ChatGPT-5.6 Luna
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "PixelCharge.hpp"
#include "ReducedPixelCharge.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <ostream>
#include <set>
#include <utility>
#include <vector>

#include "objects/DepositedCharge.hpp"
#include "objects/Pixel.hpp"
#include "objects/exceptions.h"

using namespace allpix;

ReducedPixelCharge::ReducedPixelCharge(Pixel pixel, long charge)
    : pixel_(std::move(pixel)), charge_(charge) {
}


const Pixel& ReducedPixelCharge::getPixel() const { return pixel_; }

Pixel::Index ReducedPixelCharge::getIndex() const { return getPixel().getIndex(); }

long ReducedPixelCharge::getCharge() const { return charge_; }

void ReducedPixelCharge::print(std::ostream& out) const {
    auto local_center_location = pixel_.getLocalCenter();
    auto global_center_location = pixel_.getGlobalCenter();
    auto pixel_index = pixel_.getIndex();

    out << "--- Pixel charge information\n";
    out << "Pixel: (" << pixel_index.X() << ", " << pixel_index.Y() << ")\n"
        << "Charge: " << charge_ << " e\n"
        << "Local Position: (" << local_center_location.X() << ", " << local_center_location.Y() << ", "
        << local_center_location.Z() << ") mm\n"
        << "Global Position: (" << global_center_location.X() << ", " << global_center_location.Y() << ", "
        << global_center_location.Z() << ") mm\n";
}

void ReducedPixelCharge::loadHistory() {
    /*
     * This reduced object does not retain history or propagated-charge
     * associations, so there is nothing to load.
     */
}

void ReducedPixelCharge::petrifyHistory() {
    /*
     * This reduced object does not retain history or propagated-charge
     * associations, so there is nothing to petrify.
     */

}
