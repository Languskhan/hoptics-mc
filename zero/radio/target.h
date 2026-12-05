// Hoptics Radio: what MeshCore's companion code expects a board's target.h to provide. MIT licence, see LICENSE.
#pragma once
#include "hr_board.h"
#include <helpers/SensorManager.h>
#ifdef HR_SIM
#include "hr_sim.h"
#define WRAPPER_CLASS hr::SimRadio
#else
#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#define WRAPPER_CLASS CustomSX1262Wrapper
#endif

extern hr::ZeroBoard board;
extern WRAPPER_CLASS radio_driver;
extern hr::SystemClock rtc_clock;
extern SensorManager sensors;

bool radio_init();
mesh::LocalIdentity radio_new_identity();
