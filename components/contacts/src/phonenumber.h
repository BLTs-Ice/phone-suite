#pragma once

#include <QString>

// Phone numbers as the modem and the store keep them: E.164 where the
// national form is known for this installation, digits, '+', '*' and '#' only.
namespace PhoneNumber {

// All three apps share this convention. An unspecified region leaves local
// numbers for the service to interpret without guessing a country prefix.
QString countryCode();

// "0532 123 45 67", "90 532…" and "532…" become "+90532…"; anything else
// keeps its digits and a leading '+'. An empty result is not a number.
QString normalize(const QString &text, const QString &countryCode = PhoneNumber::countryCode());

// The same subscriber, whichever of the forms above each side was written in.
bool same(const QString &a, const QString &b, const QString &countryCode = PhoneNumber::countryCode());

// What a conversation is filed under: a number in its normalized form, and a
// sender's name ("TURKCELL", "Bank-2FA") exactly as it came.
QString key(const QString &peer, const QString &countryCode = PhoneNumber::countryCode());

// A key as people read it: "+90 532 123 45 67" for a Turkish number; any
// other number or name as it is.
QString display(const QString &key);

} // namespace PhoneNumber
