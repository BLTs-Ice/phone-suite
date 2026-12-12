#pragma once

#include <QString>

// How the cellular service will split a text into SMS parts, so the compose
// field can say it before sending. It mirrors telephony.split_text(): the
// default GSM alphabet (an extension character costs two) in parts of 160,
// or 153 once there is more than one; anything outside it makes the whole
// message UCS-2, in parts of 70 or 67 UTF-16 units, a character never split.
struct SmsCount {
    bool unicode = false;
    int parts = 0;
    int used = 0; // in the last part
    int size = 0; // of a part
};

SmsCount countSms(const QString &text);
