#pragma once

#include <QString>

// All files are multilingual. The .en variants cannot detect a language.
namespace Speech {
struct Model {
    const char *name;
    const char *file;
    qint64 bytes;
    const char *sha256;
    int minAudioContext; // encoder frames (20 ms)
};

inline constexpr Model Models[] = {
    {"Base", "ggml-base-q5_1.bin", 59707625, "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898", 768},
    {"Small", "ggml-small-q5_1.bin", 190085487, "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb", 512},
    {"Medium", "ggml-medium-q5_0.bin", 539212467, "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f", 512},
};

inline const Model *named(const QString &name) {
    for (const auto &model : Models)
        if (name == QLatin1String(model.name))
            return &model;
    return nullptr;
}
} // namespace Speech
