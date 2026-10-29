/**
 * @file
 * @brief Template implementation of detector fields
 *
 * @copyright Copyright (c) 2018-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

namespace allpix {

    /**
     * Get field relative to the center of the pixel the point is contained in.
     * Outside of the sensor the field is strictly zero by definition.
     */
    template <typename T, size_t N>
    T DetectorField<T, N>::get(const ROOT::Math::XYZPoint& pos, const bool extrapolate_z) const {

        // Return empty field if no field is set
        if(type_ == FieldType::NONE) {
            return {};
        }

        // Return empty field if outside the matrix
        if(!model_->isWithinMatrix(pos)) {
            return {};
        }

        if(type_ == FieldType::CONSTANT) {
            // Constant field - return value:
            return function_({});
        }

        if(type_ == FieldType::LINEAR || type_ == FieldType::CUSTOM1D) {

            // Check if we need to extrapolate along the z axis or if is inside thickness domain:
            auto z = (extrapolate_z ? std::clamp(pos.z(), thickness_domain_.first, thickness_domain_.second) : pos.z());
            if(z < thickness_domain_.first || thickness_domain_.second < z) {
                return {};
            }

            // Linear field or custom field function with z dependency only - calculate value from configured function:
            return function_(ROOT::Math::XYZPoint(0, 0, z));
        }

        // For per-pixel fields, resort to getRelativeTo with current pixel as reference:
        if(mapping_ != FieldMapping::SENSOR) {
            // Calculate center of current pixel from index as reference point:
            auto [px, py] = model_->getPixelIndex(pos);
            auto ref = static_cast<ROOT::Math::XYPoint>(model_->getPixelCenter(px, py));

            // Get field relative to pixel center:
            return getRelativeTo(pos, ref, extrapolate_z);
        }

        // Check if we need to extrapolate along the z axis or if is inside thickness domain:
        auto z = (extrapolate_z ? std::clamp(pos.z(), thickness_domain_.first, thickness_domain_.second) : pos.z());
        if(z < thickness_domain_.first || thickness_domain_.second < z) {
            return {};
        }

        // Shift the coordinates by the offset configured for the field:
        auto x = pos.x() + offset_[0];
        auto y = pos.y() + offset_[1];

        auto pitch = model_->getPixelSize();

        // Compute corresponding field replica coordinates:
        // WARNING This relies on the origin of the local coordinate system
        auto replica_x = int_floor((x + 0.5 * pitch.x()) * normalization_[0]);
        auto replica_y = int_floor((y + 0.5 * pitch.y()) * normalization_[1]);

        // Convert to the replica frame:
        x -= (replica_x + 0.5) / normalization_[0] - 0.5 * pitch.x();
        y -= (replica_y + 0.5) / normalization_[1] - 0.5 * pitch.y();

        // Do flipping if necessary
        x *= ((replica_x % 2) == 1 ? -1 : 1);
        y *= ((replica_y % 2) == 1 ? -1 : 1);

        T ret_val;
        // Compute using the grid or a function depending on the setting
        if(type_ == FieldType::GRID) {
            // Calculate the linearized index of the bin in the field vector
            size_t index = 0;
            if(!get_grid_index(index, (x * normalization_[0]) + 0.5, (y * normalization_[1]) + 0.5, z, extrapolate_z)) {
                return {};
            }

            // Fetch the field value from the given index
            ret_val = get_impl(index, std::make_index_sequence<N>{});
        } else {
            // Calculate the field from the configured function:
            ret_val = function_(ROOT::Math::XYZPoint(x, y, z));
        }

        // Flip vector if necessary
        flip_vector_components(ret_val, replica_x % 2, replica_y % 2);
        return ret_val;
    }

    /**
     * Get a value from the field assigned to a specific pixel. This means, we cannot wrap around at the pixel edges and
     * start using the field of the adjacent pixel, but need to calculate the total distance from the lookup point in local
     * coordinates to the field origin in the given pixel.
     */
    template <typename T, size_t N>
    T DetectorField<T, N>::getRelativeTo(const ROOT::Math::XYZPoint& pos,
                                         const ROOT::Math::XYPoint& ref,
                                         const bool extrapolate_z) const {
        if(type_ == FieldType::NONE) {
            return {};
        }

        // Check if we need to extrapolate along the z axis or if is inside thickness domain:
        auto z = (extrapolate_z ? std::clamp(pos.z(), thickness_domain_.first, thickness_domain_.second) : pos.z());
        if(z < thickness_domain_.first || thickness_domain_.second < z) {
            return {};
        }

        T ret_val;
        if(type_ == FieldType::GRID) {
            // Map the coordinates onto the chosen pixel fraction
            auto [px, py, flip_x, flip_y] = map_coordinates(pos, ref);

            // Intentionally do floating-point equality comparison to avoid us landing on the edge of the field
            px -= (px == 1.0 ? std::numeric_limits<double>::epsilon() : 0.);
            py -= (py == 1.0 ? std::numeric_limits<double>::epsilon() : 0.);

            // Calculate the linearized index of the bin in the field vector
            size_t index = 0;
            if(!get_grid_index(index, px, py, z, extrapolate_z)) {
                return {};
            }

            // Fetch the field value from the given index
            ret_val = get_impl(index, std::make_index_sequence<N>{});

            // Flip vector if necessary
            flip_vector_components(ret_val, flip_x, flip_y);
        } else {
            // Calculate the coordinates relative to the reference point:
            auto x = pos.x() - ref.x() + offset_[0];
            auto y = pos.y() - ref.y() + offset_[1];

            // Calculate the field from the configured function:
            ret_val = function_(ROOT::Math::XYZPoint(x, y, z));
        }

        return ret_val;
    }

    template <typename T, size_t N>
    std::tuple<double, double, bool, bool> DetectorField<T, N>::map_coordinates(const ROOT::Math::XYZPoint& pos,
                                                                                const ROOT::Math::XYPoint& ref) const {
        // Calculate the coordinates relative to the reference point:
        auto x = pos.x() - ref.x() + offset_[0];
        auto y = pos.y() - ref.y() + offset_[1];

        // Do we need to flip the position vector components?
        auto flip_x =
            (x > 0 && (mapping_ == FieldMapping::PIXEL_QUADRANT_II || mapping_ == FieldMapping::PIXEL_QUADRANT_III ||
                       mapping_ == FieldMapping::PIXEL_HALF_LEFT)) ||
            (x < 0 && (mapping_ == FieldMapping::PIXEL_QUADRANT_I || mapping_ == FieldMapping::PIXEL_QUADRANT_IV ||
                       mapping_ == FieldMapping::PIXEL_HALF_RIGHT));
        auto flip_y =
            (y > 0 && (mapping_ == FieldMapping::PIXEL_QUADRANT_III || mapping_ == FieldMapping::PIXEL_QUADRANT_IV ||
                       mapping_ == FieldMapping::PIXEL_HALF_BOTTOM)) ||
            (y < 0 && (mapping_ == FieldMapping::PIXEL_QUADRANT_I || mapping_ == FieldMapping::PIXEL_QUADRANT_II ||
                       mapping_ == FieldMapping::PIXEL_HALF_TOP));

        // Fold onto available field scale in the range [0 , 1] - flip coordinates if necessary
        auto px = (flip_x ? -1.0 : 1.0) * x * normalization_[0];
        auto py = (flip_y ? -1.0 : 1.0) * y * normalization_[1];

        if(mapping_ == FieldMapping::PIXEL_QUADRANT_II || mapping_ == FieldMapping::PIXEL_QUADRANT_III ||
           mapping_ == FieldMapping::PIXEL_HALF_LEFT) {
            px += 1.0;
        } else if(mapping_ == FieldMapping::PIXEL_FULL || mapping_ == FieldMapping::PIXEL_HALF_TOP ||
                  mapping_ == FieldMapping::PIXEL_HALF_BOTTOM) {
            px += 0.5;
        }

        if(mapping_ == FieldMapping::PIXEL_QUADRANT_III || mapping_ == FieldMapping::PIXEL_QUADRANT_IV ||
           mapping_ == FieldMapping::PIXEL_HALF_BOTTOM) {
            py += 1.0;
        } else if(mapping_ == FieldMapping::PIXEL_FULL || mapping_ == FieldMapping::PIXEL_HALF_LEFT ||
                  mapping_ == FieldMapping::PIXEL_HALF_RIGHT) {
            py += 0.5;
        }

        // Shuffle quadrants for inverted maps
        if(mapping_ == FieldMapping::PIXEL_FULL_INVERSE) {
            px += (x >= 0 ? 0. : 1.0);
            py += (y >= 0 ? 0. : 1.0);
        }

        return {px, py, flip_x, flip_y};
    }

    // Maps the field indices onto the range of -d/2 < x < d/2, where d is the scale of the field in coordinate x.
    // This means, {x,y,z} = (0,0,0) is in the center of the field.
    template <typename T, size_t N>
    bool DetectorField<T, N>::get_grid_index(
        size_t& index, const double x, const double y, const double z, const bool extrapolate_z) const noexcept {

        // Compute indices
        // If the number of bins in x or y is 1, the field is assumed to be 2-dimensional and the respective index
        // is forced to zero. This circumvents that the field size in the respective dimension would otherwise be zero
        const auto x_ind = static_cast<size_t>(bins_[0] == 1 ? 0 : int_floor(x * static_cast<double>(bins_[0])));
        if(x_ind >= bins_[0]) {
            return false;
        }

        const auto y_ind = static_cast<size_t>(bins_[1] == 1 ? 0 : int_floor(y * static_cast<double>(bins_[1])));
        if(y_ind >= bins_[1]) {
            return false;
        }

        const auto z_ind_signed = int_floor(static_cast<double>(bins_[2]) * (z - thickness_domain_.first) /
                                            (thickness_domain_.second - thickness_domain_.first));
        // Clamp to field indices if required - we do this here (again) to not be affected by floating-point rounding.
        // The cast of a signed integer to size_t is intentional: z_ind_signed is invalid if < 0 or > bins_[2]. Casting a
        // negative value to size_t will end up at SIZE_MAX, and will therefore be above bins_[2] and hence be invalid.
        const auto z_ind =
            static_cast<size_t>(extrapolate_z ? std::clamp(z_ind_signed, 0, static_cast<int>(bins_[2]) - 1) : z_ind_signed);
        if(z_ind >= bins_[2]) {
            return false;
        }

        // Compute total index
        index = x_ind * bins_[1] * bins_[2] * N + y_ind * bins_[2] * N + z_ind * N;
        return true;
    }

    /**
     * Woohoo, template magic! Using an index_sequence to construct the templated return type with a variable number of
     * elements from the flat field vector, e.g. 3 for a vector field and 1 for a scalar field. Using a braced-init-list
     * allows to call the appropriate constructor of the return type, e.g. ROOT::Math::XYZVector or simply a double.
     */
    template <typename T, size_t N>
    template <std::size_t... I>
    auto DetectorField<T, N>::get_impl(size_t offset, std::index_sequence<I...> /*unused*/) const noexcept {
        return T{(*field_)[offset + I]...};
    }

    /**
     * @throws std::invalid_argument If the field bins are incorrect or the thickness domain is outside the sensor
     */
    template <typename T, size_t N>
    void DetectorField<T, N>::setGrid(std::shared_ptr<std::vector<double>> field, // NOLINT
                                      std::array<size_t, 3> bins,
                                      std::array<double, 3> size,
                                      FieldMapping mapping,
                                      std::array<double, 2> scales,
                                      std::array<double, 2> offset,
                                      std::pair<double, double> thickness_domain) {
        set_grid_parameters(bins, size, mapping, scales, offset, std::move(thickness_domain));

        if(bins[0] * bins[1] * bins[2] * N != field->size()) {
            throw std::invalid_argument("field does not match the given dimensions");
        }

        // Store the field
        field_ = std::move(field);
    };

    template <typename T, size_t N>
    void DetectorField<T, N>::set_grid_parameters(std::array<size_t, 3> bins,
                                                  std::array<double, 3> size,
                                                  FieldMapping mapping,
                                                  std::array<double, 2> scales,
                                                  std::array<double, 2> offset,
                                                  std::pair<double, double> thickness_domain) {
        if(model_ == nullptr) {
            throw std::invalid_argument("field not initialized with detector model parameters");
        }
        if(thickness_domain.first + 1e-9 < model_->getSensorCenter().z() - model_->getSensorSize().z() / 2.0 ||
           model_->getSensorCenter().z() + model_->getSensorSize().z() / 2.0 < thickness_domain.second - 1e-9) {
            throw std::invalid_argument("thickness domain is outside sensor dimensions");
        }
        if(thickness_domain.first >= thickness_domain.second) {
            throw std::invalid_argument("end of thickness domain is before begin");
        }

        bins_ = bins;
        mapping_ = mapping;

        // Calculate normalization of field from field size and scale factors:
        normalization_[0] = 1.0 / scales[0] / size[0];
        normalization_[1] = 1.0 / scales[1] / size[1];
        offset_[0] = offset[0] * size[0];
        offset_[1] = offset[1] * size[1];

        thickness_domain_ = std::move(thickness_domain);
        type_ = FieldType::GRID;
    }

    template <typename T, size_t N>
    void
    DetectorField<T, N>::setFunction(FieldFunction<T> function, std::pair<double, double> thickness_domain, FieldType type) {
        thickness_domain_ = std::move(thickness_domain);
        function_ = std::move(function);
        type_ = type;
    }

    /*
     * Vector field template specialization of helper function for field flipping
     */
    template <> inline void flip_vector_components<ROOT::Math::XYZVector>(ROOT::Math::XYZVector& vec, bool x, bool y) {
        vec.SetXYZ((x ? -vec.x() : vec.x()), (y ? -vec.y() : vec.y()), vec.z());
    }

    /*
     * Map field template specialization of helper function for field flipping.
     * When the lookup position has been mirrored, the table has to be mirrored as well.
     * The table is stored row-major (index = 5 * (y + 2) + (x + 2)), so all flips are done in place via swaps:
     *  - x and y: point reflection maps index i to 24 - i, i.e. the full array is reversed
     *  - x only:  each row of five entries is reversed
     *  - y only:  rows 0 <-> 4 and 1 <-> 3 are swapped
     */
    template <> inline void flip_vector_components<FieldTable>(FieldTable& table, bool x, bool y) {
        if(x && y) {
            std::reverse(table.begin(), table.end());
        } else if(x) {
            for(auto row = table.begin(); row != table.end(); row += 5) {
                std::reverse(row, row + 5);
            }
        } else if(y) {
            std::swap_ranges(table.begin(), table.begin() + 5, table.begin() + 20);
            std::swap_ranges(table.begin() + 5, table.begin() + 10, table.begin() + 15);
        }
    }

    /*
     * Scalar field template specialization of helper function for field flipping
     * Here, no inversion of the field components is required
     */
    template <> inline void flip_vector_components<double>(double& /*unused*/, bool /*unused*/, bool /*unused*/) {}

} // namespace allpix
