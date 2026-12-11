/**
 * @file
 * @brief Implementation of pixel object
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Corryvreckan authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "Pixel.hpp"

#include <ostream>

using namespace corryvreckan;

void Pixel::print(std::ostream& out) const {
    out << "Pixel " << this->column() << ", " << this->row() << ", " << this->raw() << ", " << this->charge() << ", "
        << this->timestamp();
}

void Pixel::loadHistory() {}
void Pixel::petrifyHistory() {}
