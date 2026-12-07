/**
 * @file
 * @brief Definition of object with set of particles at pixel - modified from PixelCharge by A. Steinhebel, ORNL, Dec 2026 with input from ChatGPT-5.6 Luna
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#ifndef ALLPIX_REDUCED_PIXEL_CHARGE_H
#define ALLPIX_REDUCED_PIXEL_CHARGE_H

#include <Math/DisplacementVector2D.h>
#include <TRef.h>
#include <algorithm>

#include "DepositedCharge.hpp"
#include "MCParticle.hpp"
#include "Object.hpp"
#include "Pixel.hpp"
#include "PixelCharge.hpp"
#include "PropagatedCharge.hpp"
#include "Pulse.hpp"

namespace allpix {
    /**
     * @ingroup Objects
     * @brief Set of charges at a pixel
     */
    class ReducedPixelCharge : public Object {
        friend class PixelHit;
        friend class PixelPulse;
		friend class PixelCharge;

    public:
        /**
         * @brief Construct a set of charges at a pixel
         * @param pixel Object holding the information of the pixel
         * @param charge Amount of charge stored at this pixel
         */
        ReducedPixelCharge(Pixel pixel, long charge);

        /**
         * @brief Get the pixel containing the charges
         * @return Pixel indices in the grid
         */
        const Pixel& getPixel() const;

        /**
         * @brief Shortcut to retrieve the pixel indices
         * @return Index of the pixel
         */
        Pixel::Index getIndex() const;

        /**
         * @brief Get the charge at the pixel
         * @return Total charge stored
         */
        long getCharge() const;

        /**
         * @brief Print an ASCII representation of ReducedPixelCharge to the given stream
         * @param out Stream to print to
         */
        void print(std::ostream& out) const override;

		void loadHistory() override;
		void petrifyHistory() override;

        /**
         * @brief ROOT class definition
         */
        ClassDefOverride(ReducedPixelCharge, 9); // NOLINT
        /**
         * @brief Default constructor for ROOT I/O
         */
        ReducedPixelCharge() = default;

    private:
        Pixel pixel_;
        long charge_{};
    };

    /**
     * @brief Typedef for message carrying pixel charges
     */
    using ReducedPixelChargeMessage = Message<ReducedPixelCharge>;
} // namespace allpix

#endif /* ALLPIX_REDUCED_PIXEL_CHARGE_H */
