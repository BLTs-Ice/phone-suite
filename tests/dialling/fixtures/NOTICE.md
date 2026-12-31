# Numbering data notice

The national and short-number examples and prefix patterns used to prepare these tables come from [Google libphonenumber v9.0.46](https://github.com/google/libphonenumber/tree/15ae408750dccae67aad8a4ecae13a014da7d3d2/resources).

PhoneNumberMetadata.xml · Copyright (C) 2009 The Libphonenumber Authors

ShortNumberMetadata.xml · Copyright (C) 2013 The Libphonenumber Authors

Both are provided under the [Apache License, Version 2.0](LICENSE). The TSV files are derived test inputs. They include example extraction, national formatting, digit-only access prefixes and English country labels. The source XML files are unchanged and are available at the link above.

The English labels use the local [iso-codes ISO 3166-1 data](https://salsa.debian.org/iso-codes-team/iso-codes) plus labels for AC, TA, XK and non-geographic services. A future revision of the country names can change a display label without changing the number tests.

## Source SHA-256 values

```text
b6fc0945c4e1bf7c95e79ff3086c4a853bb5cd52d167283bdd9c5a18b82f82dd  PhoneNumberMetadata.xml
4033a35f83ac06edb20974395c3bab1fda80bfd7c0539f9c9267844835494604  ShortNumberMetadata.xml
f01b812b57fba9f31ff621bf33e7c7570a01964dbeb5be2167e94decf538c89f  iso_3166-1.json
```
