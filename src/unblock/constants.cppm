export module unblock.constants;

import core.types;

// Domain-test verdict thresholds, shared between the testing unit and
// Unblock itself without an import cycle.
export constexpr u32 MAX_SUCCESS_CONECTION = 90;
export constexpr u32 MAX_ERROR_CONECTION   = 100 - MAX_SUCCESS_CONECTION;
