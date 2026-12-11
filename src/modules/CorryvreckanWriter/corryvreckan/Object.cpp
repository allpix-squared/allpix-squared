/**
 * @file
 * @brief Implementation of Object base class
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Corryvreckan authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "Object.hpp"

#include <ostream>
#include <string>
#include <utility>

using namespace corryvreckan;

Object::Object(std::string detector_id) : detector_id_(std::move(detector_id)) {}
Object::Object(double timestamp) : timestamp_(timestamp) {}
Object::Object(std::string detector_id, double timestamp) : detector_id_(std::move(detector_id)), timestamp_(timestamp) {}

std::ostream& corryvreckan::operator<<(std::ostream& out, const Object& obj) {
    obj.print(out);
    return out;
}
