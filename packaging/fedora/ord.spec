# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
# The source is an archive that tools/package makes from the repository.
Name:           ord
Version:        0.3.0
Release:        1%{?dist}
Summary:        A beautiful and fast text editor
License:        Apache-2.0 AND MIT AND OFL-1.1
Source0:        %{name}-%{version}.tar.gz
ExclusiveArch:  x86_64 aarch64

BuildRequires:  cmake ninja-build gcc-c++ gtest-devel git-core dbus-daemon
BuildRequires:  desktop-file-utils appstream
BuildRequires:  wayland-protocols-devel wayland-devel fontconfig-devel libglvnd-devel
BuildRequires:  pcre2-devel libtree-sitter-devel md4c-devel
BuildRequires:  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel
BuildRequires:  qt6-qtsvg qt6-qtimageformats
# Ord uses some private parts of Qt, which can change with each version.
%{?_qt6:Requires: %{_qt6}%{?_isa} = %{_qt6_version}}
Requires:       hicolor-icon-theme qt6-qtsvg%{?_isa}
Recommends:     qt6-qtimageformats kf6-kimageformats git-core xdg-desktop-portal

%description
Ord opens text files at once, and only a save changes them. It has tabs, a sidebar for folders,
colors for many languages, git changes, and themes for light and dark desktops.

%prep
%autosetup

%build
%cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DORD_WERROR=OFF -DORD_BENCH_HOOKS=OFF
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/ord.desktop
%ctest

%files
%license %{_datadir}/licenses/ord/
%{_bindir}/ord
%{_libdir}/ord/
%{_datadir}/applications/ord.desktop
%{_datadir}/icons/hicolor/scalable/apps/ord.svg
%{_datadir}/metainfo/ord.metainfo.xml
