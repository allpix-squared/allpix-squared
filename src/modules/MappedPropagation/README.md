---
# SPDX-FileCopyrightText: 2017-2025 CERN and the Allpix Squared authors
# SPDX-License-Identifier: CC-BY-4.0 OR MIT
title: "MappedPropagation"
description: "Mapping charge deposition locations to pixels"
module_status: "Immature"
module_maintainers: ["Simon Spannagel (<simon.spannagel@cern.ch>)"]
module_inputs: ["DepositedCharge"]
module_outputs: ["PropagatedCharge"]
---

## Description

Place a *description of this module* here

It should be duly noted that this module combines two steps of the simulation chain, namely propagation of charge carriers
and transfer to the channels of the front-end. This comes with a limitation of flexibility compared to other propagation
methods.


## Parameters

* `param`: *explanation with optional default*

## Usage

Include an *example how to use this module*
