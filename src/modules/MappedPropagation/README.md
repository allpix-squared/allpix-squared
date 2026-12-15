---
# SPDX-FileCopyrightText: 2017-2025 CERN and the Allpix Squared authors
# SPDX-License-Identifier: CC-BY-4.0 OR MIT
title: "MappedPropagation"
description: "Mapping charge deposition locations to pixels"
module_status: "Functional"
module_maintainers: ["Simon Spannagel (<simon.spannagel@cern.ch>)"]
module_inputs: ["DepositedCharge"]
module_outputs: ["PropagatedCharge"]
---

## Description

Simulates the propagation of electrons or holes through the sensitive sensor volume of the detector using pre-calculated probability lookup tables.
The lookup tables, or propagation maps, voxelize the sensor volume and provide a 5x5 pixel large probability map of final charge carrier destinations
for each of the voxels. These propagation maps can be for instance generated using the *PropagationMapWriter* as well as external tools.

This propagation mode allows extremely fast simulations with high statistics based on pre-calculated charge distribution probabilities and charge
sharing between neighboring pixels. This module also serves as the closure test for maps generated with the *PropagationMapWriter* which will be
used in other frameworks such as those intended to run full experiment simulations and require a fast but precise digitizer for semiconductor detectors.

This module takes *DepositedCharge* objects, looks up the respective probability distribution and randomly assigns the charge carrier to one of
these pixels, weighted by their probabilities. Since the sum or all destination probabilities does not have to add up to 1, charge carriers
which cannot be assigned to any of the pixels are considered lost and not propagated to the surface. This allows recreating charge loss during transport
e.g. due to radiation-induced damage or recombination processes.

The charges are placed at the sensor surface in the center of the pixel as *PropagatedCharge* objects and can be picked up by any of the transfer modules in the same way
as for other propagation modules.

## Parameters

* `file_name` : Location of file containing the propagation map data.
* `charge_per_step` : Maximum number of charge carriers to propagate together. Divides the total number of deposited charge carriers at a specific point into sets of this number of charge carriers and a set with the remaining charge carriers. A value of 10 charges per step is used by default if this value is not specified.
* `max_charge_groups`: Maximum number of charge groups to propagate from a single deposit point. Temporarily increases the value of `charge_per_step` to reduce the number of propagated groups if the deposit is larger than the value `max_charge_groups * charge_per_step`, thus reducing the negative performance impact of unexpectedly large deposits. The default value is 1000 charge groups. If it is set to 0, there is no upper limit on the number of charge groups propagated.
* `propagate_holes`: If set to `true`, holes are propagated instead of electrons. Defaults to `false`. Only one carrier type can be selected since a propagation map can only be loaded for one type of charge carrier.
* `mapping_depth` : Thickness the loaded propagation covers. The depth of the externally provided map may be smaller than the field depth. Defaults to the full sensor thickness.
* `field_mapping`: Description of the mapping of the propagation lookup table onto the sensor or pixel cell. Possible values are `SENSOR` for
  sensor-wide mapping, `PIXEL_FULL`, indicating that the map spans the full 2D plane and the field is centered around the
  pixel center, `PIXEL_HALF_TOP` or `PIXEL_HALF_BOTTOM` indicating that the field contains only one half-axis along `y`,
  `HALF_LEFT` or `HALF_RIGHT` indicating that the field contains only one half-axis along `x`, or `PIXEL_QUADRANT_I`,
  `PIXEL_QUADRANT_II`, `PIXEL_QUADRANT_III`, `PIXEL_QUADRANT_IV` stating that the field only covers the respective quadrant
  of the 2D pixel plane.
* `field_scale`:  Scaling factor of the propagation map in x- and y-direction. By default, the scaling factors are set to
  `{1, 1}` and the field is used with its physical extent stated in the field data file. To scale the field in the
  z-direction, the parameter `mapping_depth` can be used.
* `field_offset`: Offset of the propagation map from the bottom left corner of the pixel in x- and y-direction in units of pixels. With this parameter and the mapping mode `SENSOR`, the field can
  be shifted e.g. by half a pixel pitch to accommodate for lookup tables which have been simulated starting from the pixel center.
  The shift is applied in positive direction of the respective coordinate.

## Usage

A valid configuration for this module is the following:

```ini
[MappedPropagation]
file_name = "my_propagation_map"
field_mapping = PIXEL_FULL
propagate_holes = false
```
