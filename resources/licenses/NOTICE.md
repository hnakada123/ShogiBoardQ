# ShogiBoardQ / Qt

ShogiBoardQ は Qt を使用しています。 / ShogiBoardQ uses Qt.

Qt — Copyright (C) The Qt Company Ltd. and other contributors.

ShogiBoardQ は GNU GPL version 3 で配布されます。Qt のオープンソース版を
使用し、Qt Base（Core / Gui / Widgets / Network / Concurrent / Sql など）と
Qt Multimedia は LGPLv3 または GPL の条件に従います。
各ファイルの著作権表示・ライセンス条件が適用されます。

ShogiBoardQ is distributed under GNU GPL version 3. It uses the open-source
edition of Qt: Qt Base and Qt Multimedia under LGPLv3 or GPL terms.
Individual files retain their own notices and licenses.

- [GNU GPL v3](qrc:/licenses/GPL-3.0.txt)
- [GNU LGPL v3](qrc:/licenses/LGPL-3.0.txt)
- [ソースコードの入手・再ビルド / Source code and rebuilding](qrc:/licenses/SOURCE_CODE.md)
- [Qt licensing](https://doc.qt.io/qt-6/licensing.html)

Qt 内の第三者コードには、それぞれのライセンスが適用されます。
配布版の licenses/qt ディレクトリに元のライセンス文書と著作権表示を収録します。
第三者コードの原文は対応ソースにも含まれます。

Third-party code inside Qt has separate licenses. Original license texts,
copyright notices and attribution metadata are included in licenses/qt in
binary distributions, and in the corresponding source archives.

Linux の AppImage には、Qt のほかに Arch Linux のパッケージから取得したライブラリ
（glib、PulseAudio、OpenSSL など）を同梱しています。各ライブラリにはそれぞれの
ライセンスが適用されます。一覧と本文は「同梱ライブラリのライセンス一覧」
（licenses/THIRD-PARTY-NOTICES.md）にあります。

Besides Qt, the Linux AppImage bundles libraries from Arch Linux packages (such as
glib, PulseAudio and OpenSSL), each under its own license. They are listed with their
license texts in "Bundled library licenses" (licenses/THIRD-PARTY-NOTICES.md).

P2P対局は libsodium（https://libsodium.org/ 、ISC License）を使用しています
（Windows 版・macOS 版・Linux の AppImage に同梱。ライセンスの本文はこの文書の末尾）。
P2P対局の通信プロセス（shogiboardq-peer）は Rust で書かれ、rust-libp2p などの
Rust のライブラリを取り込んでいます。各ライブラリにはそれぞれのライセンスが
適用されます。一覧と本文は
「[P2P対局のライブラリのライセンス一覧](qrc:/licenses/RUST-NOTICES.md)」にあります。

P2P対局のプレイヤー鍵を OS の鍵の保管庫に置くために QtKeychain
（https://github.com/frankosterfeld/qtkeychain 、BSD 3-Clause License）を使用しています
（Windows 版と macOS 版はアプリに取り込み、Linux の AppImage は同梱。ライセンスの本文はこの文書の末尾）。

P2P games use libsodium (https://libsodium.org/, ISC License; bundled in the
Windows and macOS packages and in the Linux AppImage; its license text is at the
end of this document). The communication process of P2P games (shogiboardq-peer)
is written in Rust and is built from Rust libraries such as rust-libp2p, each under
its own license. They are listed with their license texts in
"[Licenses of the libraries for P2P games](qrc:/licenses/RUST-NOTICES.md)".

To store the player key of P2P games in the OS keychain, QtKeychain
(https://github.com/frankosterfeld/qtkeychain, BSD 3-Clause License) is used (built
into the Windows and macOS apps and bundled in the Linux AppImage; its license text is
at the end of this document).

「オリジナル駒を制作」の楷書体として、フォント Yuji Syuku
（https://github.com/Kinutafontfactory/Yuji 、SIL Open Font License 1.1）を変更せずに同梱しています
（同梱の駒の画像のフォルダの fonts/。ライセンスの本文はこの文書の末尾と、フォントファイルと同じフォルダにあります）。

The font Yuji Syuku (https://github.com/Kinutafontfactory/Yuji, SIL Open Font License 1.1)
is bundled unmodified as the Kaisho font of "Create Custom Pieces" (in fonts/ of the
bundled piece image folder; its license text is at the end of this document and next to
the font file).

Qt の改変、互換性のあるライブラリへの差し替え、およびそのデバッグに必要な
リバースエンジニアリングを禁止する追加条件は設けていません。
ソフトウェアは適用ライセンスの定める範囲で無保証です。

No additional restriction is imposed on modifying Qt, replacing it with an
interface-compatible library, or reverse engineering to debug such changes.
The software is provided without warranty as specified in its licenses.

## libsodium

    ISC License

    Copyright (c) 2013-2026
    Frank Denis <j at pureftpd dot org>

    Permission to use, copy, modify, and/or distribute this software for any
    purpose with or without fee is hereby granted, provided that the above
    copyright notice and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
    WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
    ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
    ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
    OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

## QtKeychain

    BSD 3-Clause License

    Copyright (C) 2011-2015 Frank Osterfeld <frank.osterfeld@gmail.com>
    Copyright (C) 2016 Mathias Hasselmann <mathias.hasselmann@kdab.com>

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions
    are met:

    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.
    3. The name of the author may not be used to
       endorse or promote products derived from this software without
       specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
    IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
    OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
    IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
    INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
    NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
    THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Yuji Syuku

    Copyright 2021 The Yuji Project Authors (https://github.com/Kinutafontfactory/Yuji)

    This Font Software is licensed under the SIL Open Font License, Version 1.1.
    This license is copied below, and is also available with a FAQ at:
    http://scripts.sil.org/OFL


    -----------------------------------------------------------
    SIL OPEN FONT LICENSE Version 1.1 - 26 February 2007
    -----------------------------------------------------------

    PREAMBLE
    The goals of the Open Font License (OFL) are to stimulate worldwide
    development of collaborative font projects, to support the font creation
    efforts of academic and linguistic communities, and to provide a free and
    open framework in which fonts may be shared and improved in partnership
    with others.

    The OFL allows the licensed fonts to be used, studied, modified and
    redistributed freely as long as they are not sold by themselves. The
    fonts, including any derivative works, can be bundled, embedded,
    redistributed and/or sold with any software provided that any reserved
    names are not used by derivative works. The fonts and derivatives,
    however, cannot be released under any other type of license. The
    requirement for fonts to remain under this license does not apply
    to any document created using the fonts or their derivatives.

    DEFINITIONS
    "Font Software" refers to the set of files released by the Copyright
    Holder(s) under this license and clearly marked as such. This may
    include source files, build scripts and documentation.

    "Reserved Font Name" refers to any names specified as such after the
    copyright statement(s).

    "Original Version" refers to the collection of Font Software components as
    distributed by the Copyright Holder(s).

    "Modified Version" refers to any derivative made by adding to, deleting,
    or substituting -- in part or in whole -- any of the components of the
    Original Version, by changing formats or by porting the Font Software to a
    new environment.

    "Author" refers to any designer, engineer, programmer, technical
    writer or other person who contributed to the Font Software.

    PERMISSION & CONDITIONS
    Permission is hereby granted, free of charge, to any person obtaining
    a copy of the Font Software, to use, study, copy, merge, embed, modify,
    redistribute, and sell modified and unmodified copies of the Font
    Software, subject to the following conditions:

    1) Neither the Font Software nor any of its individual components,
    in Original or Modified Versions, may be sold by itself.

    2) Original or Modified Versions of the Font Software may be bundled,
    redistributed and/or sold with any software, provided that each copy
    contains the above copyright notice and this license. These can be
    included either as stand-alone text files, human-readable headers or
    in the appropriate machine-readable metadata fields within text or
    binary files as long as those fields can be easily viewed by the user.

    3) No Modified Version of the Font Software may use the Reserved Font
    Name(s) unless explicit written permission is granted by the corresponding
    Copyright Holder. This restriction only applies to the primary font name as
    presented to the users.

    4) The name(s) of the Copyright Holder(s) or the Author(s) of the Font
    Software shall not be used to promote, endorse or advertise any
    Modified Version, except to acknowledge the contribution(s) of the
    Copyright Holder(s) and the Author(s) or with their explicit written
    permission.

    5) The Font Software, modified or unmodified, in part or in whole,
    must be distributed entirely under this license, and must not be
    distributed under any other license. The requirement for fonts to
    remain under this license does not apply to any document created
    using the Font Software.

    TERMINATION
    This license becomes null and void if any of the above conditions are
    not met.

    DISCLAIMER
    THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT
    OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL THE
    COPYRIGHT HOLDER BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
    INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL
    DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
    FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM
    OTHER DEALINGS IN THE FONT SOFTWARE.
