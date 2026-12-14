#include "protocol/dscrgoodies.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

// Based on Dixonary's implementation
// https://github.com/dixonary/mfds-server/blob/09be9f26876588b1d13d28832c2fe547343202fc/public/mfds.js#L288
QColor DscrCallsign::calcCanonicalColour(qint64 callsign) {
    // 137.5 deg is approximately the golden angle
    double hue = std::fmod(137.5 * callsign, 360.0) / 360.0f;
    return QColor::fromHslF(float(hue), 1.0f, 0.7f);
}

// Based on 3544's implementation
// https://github.com/electraminer/relay3544/blob/002a0abd4ca253ad3ad91be2c37be9dc78888c10/src/spoilers/Song.ts#L148
DscrSpecialMusic DscrCallsign::calcCanonicalLeitmotif(qint64 callsign) {
    // C4 major scale in equal temperament, floored towards an integer hertz frequency
    static constexpr float NOTES[] = {
        261.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        293.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        329.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        349.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        392.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        440.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        493.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND,
        523.0f * DscrSpecialMusic::SECOND_PER_HE6SECOND
    };
    static constexpr float NOTE_DURATION = 0.1f / DscrSpecialMusic::SECOND_PER_HE6SECOND;
    // Most significant digit to least significant digit traversal of the absolute value of the callsign, left-padding zeroes
    static constexpr qsizetype NOTE_MINIMUM = 4;
    static constexpr qsizetype NOTE_MAXIMUM = 4;

    quint64 callsignAbs = std::abs(callsign);
    qsizetype callsignDigits = (64 + 2 - qCountLeadingZeroBits(callsignAbs)) / 3;

    qsizetype digitOffset = std::max(callsignDigits, NOTE_MINIMUM);
    qsizetype digitCount = std::min(digitOffset, NOTE_MAXIMUM);

    QVector<DscrSpecialMusic::Item> notes;

    for(qsizetype i = 0; i < digitCount; i++) {
        qsizetype shift = 3 * (digitOffset - 1 - i);
        quint64 digit = (callsignAbs >> shift) & 0b111;
        notes.append({ DscrSpecialMusic::Note {
            float(i) * NOTE_DURATION,
            NOTE_DURATION,
            NOTES[digit]
        } });
    }

    DscrSpecialMusic music;
    music.music.group = std::make_shared<const QVector<DscrSpecialMusic::Item>>(notes);

    return music;
}
