#pragma once

// Meta-type declarations shared across the composition root.
//
// core::StudentResult crosses a queued signal/slot connection from the
// pipeline worker thread to the UI thread, so it must be a declared
// meta-type and registered with qRegisterMetaType() before the first
// emission (main.cpp does that).

#include <exam_scanner/core/result.hpp>

#include <QMetaType>

Q_DECLARE_METATYPE(exam_scanner::core::StudentResult)
