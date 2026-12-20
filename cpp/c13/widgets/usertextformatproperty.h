#pragma once

#include <QTextFormat>

enum UserTextFormatProperty {
    MessageIdqint64 = QTextFormat::Property::UserProperty,
    TimeQDateTime,
    SignalIdqint64,
    Callsign,
    OrbPlot,
    Music,
};
