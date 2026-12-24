# Made by `make rpm`, which passes the version. Without invites (libdatachannel) and sheet music, as a distribution builds it.
%{!?pkg_version:%global pkg_version 0.9.0}

Name:           linthesia
Version:        %{pkg_version}
Release:        1%{?dist}
Summary:        Game for learning to play the piano
License:        GPL-2.0-only
URL:            https://github.com/arvin-dt/linthesia
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  gettext
BuildRequires:  git-core
BuildRequires:  pkgconfig(alsa)
BuildRequires:  pkgconfig(sqlite3)
BuildRequires:  pkgconfig(sdl2)
BuildRequires:  pkgconfig(SDL2_ttf)
BuildRequires:  pkgconfig(SDL2_image)
BuildRequires:  pkgconfig(glib-2.0)
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib
Recommends:     fluidsynth
Recommends:     fluid-soundfont-gm

%description
Linthesia teaches the piano. Play a MIDI keyboard, or the computer keyboard,
along with a MIDI file while the notes fall toward the keys. It practises
hands and sections, records, plays together over a network, and keeps your
progress.

%prep
%autosetup

%build
%meson
%meson_build

%install
%meson_install
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/%{name}.desktop
%meson_test --suite game

%files -f %{name}.lang
%license COPYING
%doc README.md CHANGELOG
%{_bindir}/%{name}
%{_datadir}/%{name}/
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.*
%{_datadir}/metainfo/%{name}.metainfo.xml
%{_mandir}/man1/%{name}.1*

%changelog
* Thu Dec 24 2026 rvn-d0t <arvin.dt@gmail.com> - 0.9.0-1
- Maintained continuation of linthesia 0.8.0, see CHANGELOG
