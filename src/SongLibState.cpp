// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#include "config.h"
#include "SongLibState.h"
#include "DataPaths.h"
#include "TileIcons.h"
#include "FilePicker.h"
#include "Playability.h"
#include "AudioScan.h"
#include "AudioSources.h"
#include "Versions.h"
#include "ScoreImport.h"
#include "SheetTracks.h"
#include "Uploads.h"
#include "SongPaths.h"
#include "UploadsState.h"
#include "SheetMusic.h"
#include "StringUtil.h"
#include "MyMusic.h"
#include "VolumeSlider.h"
#include "LibrarySearch.h"
#include "ProfilePanel.h"
#include "Ensemble.h"
#include "Playlists.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <sys/stat.h>
#include "Textures.h"
#include "UserSettings.h"
#include "MenuLayout.h"
#include "Devices.h"
#include "SongInstrument.h"
#include "TrackSelectionState.h"
#include "PlayingState.h"
#include "TrackStore.h"
#include "FreePlayState.h"
#include "ProgressState.h"
#include "HelpState.h"
#include "LinthesiaError.h"

#include "libmidi/Midi.h"

#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

// Above the songs while searching, for the level buttons
const static int LevelRowY = Layout::ScreenMarginY + 8;
const static int LevelRowHeight = 28;
const static int LevelRowSpace = 24;
const static int LevelButtons = Playability::Grade::Expert + 1;  // and All

// Seconds, the shortest a song found may be. Drills and exercises are shorter than 40.
const static int Lengths[] = { 0, 40, 60, 120, 180 };
const static size_t LengthCount = sizeof(Lengths) / sizeof(Lengths[0]);

void SongLibState::Init() {

    m_base_path = UserSetting::Get(SONG_LIB_PATH_KEY, DataPaths::Music());
    m_my_music = MyMusic::Path();

    while (m_base_path.length() > 1 && m_base_path[m_base_path.length() - 1] == '/')
        m_base_path.erase(m_base_path.length() - 1);

    // The library may have been moved or removed
    if (!MyMusic::IsDirectory(m_base_path))
        m_base_path = DataPaths::Music();

    m_current_path = UserSetting::Get(SONG_LIB_DIR_SETTINGS_KEY, m_base_path);
    if (m_home || !MyMusic::IsDirectory(m_current_path)) {
        m_current_path = m_base_path;
        UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
    }

    m_current_page = 0;

    if (!m_home && s_searching)
        StartSearch(s_query, s_level, s_length);
    else if (!m_home && s_in_playlists)
        OpenPlaylists(s_playlist);
    else
        UpdateSongTiles();

    m_profile.SetCompact();

    // Beside the profile, as Progress is at the bottom
    m_appearance.SetPosition(1);
    PlaceControls();
}

int SongLibState::ContentLeft() {
    int columns_margins = ColumnMargin * (m_columns - 1);
    int columns_content = SongTileWidth * m_columns;
    
    int content_left_slim  = (GetStateWidth()  - SongTileWidth) / 2;

    int content_left_wide  = (GetStateWidth()  - columns_content - columns_margins) / 2;

    return (m_columns > 1) ? content_left_wide  : content_left_slim;
}

int SongLibState::ContentRight() {
    int columns_margins = ColumnMargin * (m_columns - 1);
    int columns_content = SongTileWidth * m_columns;
    
    int content_left_slim  = (GetStateWidth()  - SongTileWidth) / 2;
    int content_right_slim = content_left_slim + SongTileWidth;

    int content_left_wide  = (GetStateWidth()  - columns_content - columns_margins) / 2;
    int content_right_wide = content_left_wide + columns_content + columns_margins;

    return (m_columns > 1) ? content_right_wide : content_right_slim;
}

static bool IsInside(const string &path, const string &folder) {
    return !folder.empty() &&
        (path == folder || path.compare(0, folder.size() + 1, folder + "/") == 0);
}

bool SongLibState::IsHome() const {
    return !m_searching && !m_in_playlists && m_current_path == m_base_path;
}

string SongLibState::PathTitle() const {
    if (m_searching)
        return "Search: " + m_query + (m_typing ? "_" : "");

    if (m_in_playlists)
        return m_playlist.empty() ? "Playlists" : "Playlists/" + m_playlist;

    if (IsHome())
        return "";

    if (IsInside(m_current_path, m_my_music))
        return "My Music" + m_current_path.substr(m_my_music.size());

    if (IsInside(m_current_path, m_base_path))
        return m_current_path.substr(m_base_path.size() + 1);

    return m_current_path;
}

// https://stackoverflow.com/questions/1380463/sorting-a-vector-of-custom-objects
struct songtile_less_than_key
{
    inline bool operator() (const SongTile& struct1, const SongTile& struct2)
    {
        return (struct1.GetSortPath() < struct2.GetSortPath());
    }
};

// Those that are shown, sorted
// Whether an action of My Music can't be used, as a program it needs isn't
// there: what it needs, shown on its tile, and why, when it's opened
static bool Unavailable(SongTile::Action action, const string &name, string &needs, string &why) {
    (void)name;
    // A recording, or a link's, is read by linthesia-audio
    const bool reads_audio = !AudioScan::Program().empty();
    switch (action) {
    case SongTile::AddMusic:
        if (FilePicker::Available())
            return false;
        needs = "Needs zenity or kdialog";
        why = "Drop files onto this window, or install zenity or kdialog to add them";
        return true;
    case SongTile::RecordAudio:
        if (AudioCapture::Tools(AudioCapture::Microphone).empty() && AudioCapture::Tools(AudioCapture::Playback).empty()) {
            needs = "Needs a recording program";
            why = AudioCapture::Missing(AudioCapture::Microphone);
            return true;
        }
        if (reads_audio)
            return false;
        needs = "Needs linthesia-audio";
        why = "Recordings are read by linthesia-audio, which isn't installed. See Audio in Help.";
        return true;
    case SongTile::AddLink: {
        const string missing = AudioLink::Missing();
        if (!missing.empty()) {
            needs = "Needs " + missing;
            why = missing + " is needed. See Audio in Help.";
            return true;
        }
        if (reads_audio)
            return false;
        needs = "Needs linthesia-audio";
        why = "A link's sound is read by linthesia-audio, which isn't installed. See Audio in Help.";
        return true;
    }
    default:
        return false;
    }
}

static vector<string> FolderNames(const string &path, const string &my_music) {
    vector<string> names;
    if (DIR *dir = opendir(path.c_str())) {
        while (struct dirent *ent = readdir(dir)) {
            const string name = ent->d_name, whole = path + "/" + name;
            if (name[0] != '.' && whole != my_music + "/Sheet Music" && MyMusic::IsDirectory(whole))
                names.push_back(name);
        }
        closedir(dir);
    }
    sort(names.begin(), names.end());
    return names;
}

// The one this folder has beside the others, where it was opened
int SongLibState::FolderColor() const {
    if (m_current_path == m_my_music)
        return TileIcons::MyMusicColor;

    const size_t slash = m_current_path.find_last_of('/');
    if (IsHome() || slash == string::npos)
        return TileIcons::NoColor;

    const vector<string> names = FolderNames(m_current_path.substr(0, slash), m_my_music);
    const auto found = lower_bound(names.begin(), names.end(), m_current_path.substr(slash + 1));
    return found != names.end() && *found == m_current_path.substr(slash + 1) ?
        TileIcons::FolderColors(names)[found - names.begin()] : TileIcons::NoColor;
}

void SongLibState::UpdateSongTiles() {

    StopSample();
    
    m_song_tiles.clear();

    m_deleting = "";
    if (m_searching || m_in_playlists) {
        if (m_searching)
            UpdateSearchTiles();
        else
            UpdatePlaylistTiles();
        Resize();
        return;
    }

    Tga *graphics = GetTexture(EmptyBox);

    // A folder that can't be read is just empty
    if (DIR *dir = opendir(m_current_path.c_str())) {

        while (struct dirent *ent = readdir(dir)) {
            const string name = ent->d_name;
            const string path = m_current_path + "/" + name;

            if (name[0] == '.')
                continue;

            // This follows links
            const bool is_dir = MyMusic::IsDirectory(path);
            if (!is_dir && !MyMusic::IsMidiName(name))
                continue;

            // What's made from songs isn't songs
            if (is_dir && path == m_my_music + "/Sheet Music")
                continue;

            m_song_tiles.push_back(SongTile(0, 0, path, FileSelector::TrimFilename(name), is_dir, graphics));
            m_song_tiles.back().SetRename(MyMusic::CanRename(path));
            // Not of what was made so already
            m_song_tiles.back().SetMatch(!is_dir && MyMusic::CanRename(path) && !Versions::IsVersion(path) &&
                                         name.find("(as played") == string::npos && !AudioScan::Program().empty());
        }
        closedir(dir);
    }

    std::sort(m_song_tiles.begin(),m_song_tiles.end(), songtile_less_than_key());

    // Folders are told apart by their colors, and songs have that of their folder
    const vector<string> names = FolderNames(m_current_path, m_my_music);
    const vector<int> colors = TileIcons::FolderColors(names);
    const int own = FolderColor();
    for (SongTile &t : m_song_tiles) {
        const string name = t.GetPath().substr(t.GetPath().find_last_of('/') + 1);
        const auto found = lower_bound(names.begin(), names.end(), name);
        t.SetColor(!t.IsDir() ? own : found != names.end() && *found == name ? colors[found - names.begin()]
                                                                             : TileIcons::NoColor);
    }

    if (IsHome() && !m_my_music.empty() && m_my_music != m_base_path)
    {
        m_song_tiles.insert(m_song_tiles.begin(), SongTile(0, 0, m_my_music, "My Music", true, graphics));
        m_song_tiles[0].SetMyMusic();
    }

    // Not files, so they have no path
    if (IsHome())
    {
        SongTile free_play(0, 0, "", "Free Play", true, graphics), search(0, 0, "", "Search", true, graphics);
        SongTile playlists(0, 0, "", "Playlists", true, graphics);
        free_play.SetAction(SongTile::FreePlay);
        search.SetAction(SongTile::Search);
        search.SetGrade("In every folder");
        playlists.SetAction(SongTile::Playlists);
        const size_t lists = Playlists::Names().size();
        playlists.SetGrade(lists == 0 ? "Add songs from Search" : lists == 1 ? "1 playlist" : STRING(lists << " playlists"));
        m_song_tiles.insert(m_song_tiles.begin(), { free_play, search, playlists });
    }

    if (m_current_path == m_my_music) {
        SongTile add(0, 0, "", "Add music", true, graphics), uploads(0, 0, "", "Uploads", true, graphics);
        SongTile record(0, 0, "", "Record audio", true, graphics), link(0, 0, "", "Add from a link", true, graphics);
        add.SetAction(SongTile::AddMusic);
        uploads.SetAction(SongTile::ShowUploads);
        record.SetAction(SongTile::RecordAudio);
        link.SetAction(SongTile::AddLink);
        // Until what they need is installed (make extras), which is looked
        // for again each time My Music is opened
        for (SongTile *tile : { &add, &record, &link }) {
            string needs, why;
            if (Unavailable(tile->GetAction(), tile->GetName(), needs, why))
                tile->SetUnavailable(needs, why);
        }
        m_song_tiles.insert(m_song_tiles.begin(), { add, uploads, record, link });
    }

    //Assign coordinates for the first time
    Resize();
}

bool SongLibState::s_searching = false;
string SongLibState::s_query;
int SongLibState::s_level = -1;
size_t SongLibState::s_length = 0;

double SongLibState::MinSeconds() const {
    return Lengths[m_length];
}

string SongLibState::LengthText() const {
    const int s = Lengths[m_length];
    return s == 0 ? "Any length" : s < 60 ? STRING("Over " << s << " s") : STRING("Over " << s / 60 << " min");
}

void SongLibState::StartSearch(const string &query, int level, size_t length) {
    StopSample();
    m_message = "";
    m_in_playlists = false;
    m_playlist = "";
    m_searching = true;
    m_query = query;
    m_level = level;
    m_length = length < LengthCount ? length : 0;
    m_graded = 0;
    // What was typed before gives way to it
    if (m_typing) {
        TextInput::End();
        m_typing = false;
    }
    m_focus = -1;
    m_current_page = 0;

    vector<LibrarySearch::Root> roots(1, LibrarySearch::Root{ m_base_path, "" });
    // Only as its own root when it's apart from the library, or every song in it
    // would be listed twice: once bundled, once under My Music (as at home)
    if (!m_my_music.empty() && m_my_music != m_base_path)
        roots.push_back(LibrarySearch::Root{ m_my_music, "My Music" });
    m_all_songs = LibrarySearch::AllSongs(roots, m_my_music + "/Sheet Music");

    SyncTyping();
    UpdateSongTiles();
}

void SongLibState::EndSearch() {
    m_searching = false;
    m_query = "";
    m_level = -1;
    m_length = 0;
    m_all_songs.clear();
    m_graded = 0;
    SyncTyping();
}

void SongLibState::UpdateSearchTiles() {
    if (m_query.find_first_not_of(' ') == string::npos && !Filtered())
        return;

    // Those already there stay, as more are found after them while songs are graded
    Tga *graphics = GetTexture(EmptyBox);
    const vector<const LibrarySearch::Song *> found = LibrarySearch::Find(m_all_songs, m_query, m_level, MinSeconds());
    for (size_t i = m_song_tiles.size(); i < found.size(); ++i) {
        m_song_tiles.push_back(SongTile(0, 0, found[i]->path, found[i]->name, false, graphics));
        m_song_tiles.back().SetWhere(found[i]->where);
        m_song_tiles.back().SetList(SongTile::ListAdd);
    }
}

void SongLibState::GradeSongs() {
    if (!m_searching || m_graded >= m_all_songs.size())
        return;

    // Little at a time, so the game doesn't stop. Songs are found in the order they're
    // shown, so those found meanwhile come after the tiles there are.
    const auto until = chrono::steady_clock::now() + chrono::milliseconds(10);
    const size_t before = m_song_tiles.size();
    bool found = false;
    while (m_graded < m_all_songs.size() && chrono::steady_clock::now() < until) {
        LibrarySearch::Song &song = m_all_songs[m_graded++];
        const Playability::Grade grade = Playability::OfFile(song.path);
        song.level = grade.level;
        song.seconds = grade.seconds;
        found = found || (Filtered() && (m_level < 0 || song.level == m_level) && song.seconds >= MinSeconds());
    }

    if (found) {
        UpdateSearchTiles();
        if (m_song_tiles.size() != before)
            UpdateSongTilesPage();
    }
}

bool SongLibState::s_in_playlists = false;
string SongLibState::s_playlist;

void SongLibState::OpenPlaylists(const string &playlist) {
    StopSample();
    if (m_searching)
        EndSearch();
    m_message = "";
    m_in_playlists = true;
    m_playlist = playlist;
    m_focus = -1;
    m_current_page = 0;
    UpdateSongTiles();
}

void SongLibState::UpdatePlaylistTiles() {
    Tga *graphics = GetTexture(EmptyBox);
    if (m_playlist.empty()) {
        for (const string &name : Playlists::Names()) {
            m_song_tiles.push_back(SongTile(0, 0, "", name, true, graphics));
            m_song_tiles.back().SetAction(SongTile::Playlist);
            m_song_tiles.back().SetGrade(LibrarySearch::CountText(static_cast<int>(Playlists::Songs(name).size())));
            m_song_tiles.back().SetList(SongTile::ListDelete);
            m_song_tiles.back().SetExport(true);
            m_song_tiles.back().SetPlayAll(true);
        }
        return;
    }

    // In the order they were added, and with where they are
    for (const string &path : Playlists::Songs(m_playlist)) {
        const string folder = path.substr(0, path.find_last_of('/'));
        const string where = IsInside(folder, m_my_music) ? "My Music" + folder.substr(m_my_music.size())
                           : folder == m_base_path ? ""
                           : IsInside(folder, m_base_path) ? folder.substr(m_base_path.size() + 1) : folder;
        m_song_tiles.push_back(SongTile(0, 0, path, FileSelector::TrimFilename(path.substr(path.find_last_of('/') + 1)), false, graphics));
        m_song_tiles.back().SetWhere(where);
        m_song_tiles.back().SetList(SongTile::ListRemove);
    }
}

void SongLibState::ListButton(size_t i) {
    StopSample();
    const SongTile &tile = m_song_tiles[i];
    const int page = m_current_page;

    switch (tile.GetList()) {
    case SongTile::ListAdd:
        // The words aren't typed meanwhile
        if (m_typing) {
            TextInput::End();
            m_typing = false;
        }
        m_skip_next_mouse_up = true;
        m_playlist_panel.Open(tile.GetPath());
        return;
    case SongTile::ListRemove:
        Playlists::Remove(m_playlist, tile.GetPath());
        m_message = "Taken out of " + m_playlist;
        break;
    case SongTile::ListDelete:
        m_deleting = tile.GetName();
        m_song_tiles[i].SetList(SongTile::ListSure);
        m_message = "Delete the playlist " + m_deleting + "? Its songs stay where they are.";
        return;
    case SongTile::ListSure: {
        const string name = tile.GetName();
        Playlists::Delete(name);
        m_message = "Deleted the playlist " + name;
        break;
    }
    case SongTile::NoList:
        return;
    }

    // On the same page, as far as there is one
    UpdateSongTiles();
    m_current_page = min(page, m_page_count - 1);
    UpdateSongTilesPage();
}

void SongLibState::SyncTyping() {
    const bool wanted = m_searching && !AnyPanelOpen() && !m_profile.IsOpen() && !m_appearance.IsOpen() &&
                        !m_network.IsOpen();
    if (wanted && !m_typing) {
        TextInput::Begin(m_query, 60);
        TextInput::PassNavigation();
        m_typing = true;
    }
    else if (!wanted && m_typing) {
        TextInput::End();
        m_typing = false;
    }
}

void SongLibState::Finish() {
    StopSample();
    m_rename.Close();
    m_record.Close();
    m_link.Close();
    s_searching = m_searching;
    s_query = m_query;
    s_level = m_level;
    s_length = m_length;
    s_in_playlists = m_in_playlists;
    s_playlist = m_playlist;
    m_playlist_panel.Close();
    m_searching = false;
    SyncTyping();
}

void SongLibState::Resize() {

    UpdateSongTilesPage();

    PlaceControls();
}

void SongLibState::PlaceControls() {
    const int width = GetStateWidth(), height = GetStateHeight();

    m_path_up_button = Layout::BottomLeft(0, height);
    m_home_button.PlaceAtBottom(height);
    m_progress_button = Layout::BottomLeft(1, height);
    m_search_button = Layout::BottomLeft(2, height);
    m_playlists_button = Layout::BottomLeft(3, height);
    m_song_button = Layout::BottomLeft(4, height);

    m_help_button = ButtonState(Header::ControlX(2, width), 12, Header::ControlWidth, 26);
    // Left of Fullscreen, and as small
    m_exit_button = FullscreenButton::ExitInHeader(width);

    m_next_page_button = Layout::BottomRight(0, width, height);
    m_prev_page_button = Layout::BottomRight(1, width, height);

    // Over the songs, or across the window if there's one column of them
    m_level_buttons.clear();
    if (m_searching) {
        const bool slim = m_columns < 2;
        m_level_buttons = Layout::ChoiceRow(LevelButtons + 1, slim ? Layout::ScreenMarginX : ContentLeft(),
                                            slim ? width - Layout::ScreenMarginX : ContentRight(),
                                            LevelRowY, LevelRowHeight, 130);
        m_length_button = m_level_buttons.back();
        m_level_buttons.pop_back();
    }
    else
        m_length_button = ButtonState();

    // Only arrows, if the words don't fit beside the others
    const ButtonState &last = m_state.midi ? m_song_button : m_playlists_button;
    m_page_arrows = last.x + last.w + 12 > m_prev_page_button.x;
    if (m_page_arrows) {
        m_next_page_button.w = m_prev_page_button.w = Layout::HomeButtonWidth;
        m_next_page_button.x = width - Layout::ScreenMarginX - Layout::HomeButtonWidth;
        m_prev_page_button.x = m_next_page_button.x - Layout::BottomButtonGap - Layout::HomeButtonWidth;
    }

    // Search is also a tile at home, so it gives way to the song if even the arrows don't fit
    m_search_shown = !m_state.midi || last.x + last.w + 12 <= m_prev_page_button.x;
    if (!m_search_shown) {
        m_song_button = m_playlists_button;
        m_playlists_button = m_search_button;
        m_search_button = ButtonState();
    }

    m_appearance.Resize(GetStateWidth(), GetStateHeight());
    m_profile.Resize(GetStateWidth(), GetStateHeight());
    m_network.Resize(GetStateWidth(), GetStateHeight());
}

void SongLibState::UpdateSongTilesPage() {
    int initial_y = Layout::ScreenMarginY + SongTileHeight / 2 + (m_searching ? LevelRowSpace : 0);
    int each_y = SongTileHeight + SongTileHeight / 4;

    // Can't we place songs in two columns?
    int max_columns = 2;
    bool slim = GetStateWidth() < ColumnMargin + SongTileWidth * max_columns;
    m_columns = slim ? 1 : max_columns;

    int rows = (GetStateHeight() - initial_y - Layout::ScreenMarginY) / each_y;
    int tiles_per_page = rows * m_columns;
    m_tiles_per_page = max(1, tiles_per_page);
    
    std::vector<SongTile>::size_type tiles_total = m_song_tiles.size();
    m_page_count = (tiles_per_page <= 0 || tiles_total == 0) ? 1 :
        static_cast<int>((tiles_total + tiles_per_page - 1) / tiles_per_page);

    // A bigger window may have fewer pages
    m_current_page = min(m_current_page, m_page_count - 1);

    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        m_song_tiles[i].SetVisible(false);
    }

    for(std::vector<SongTile>::size_type i = m_current_page * tiles_per_page; i < m_song_tiles.size() && i < static_cast<size_t>(tiles_per_page * (m_current_page + 1)); i++) {

        int tx = 0;
        int ty = 0;
        if (slim) {
            tx = (GetStateWidth() - SongTileWidth) / 2;
            ty = initial_y + each_y * (i - m_current_page * tiles_per_page);
        }
        else {
            int column = i % m_columns;
            int columns_base_offset = (GetStateWidth() - SongTileWidth * m_columns - ColumnMargin * (m_columns - 1)) / 2;
            tx = columns_base_offset + column * (ColumnMargin + SongTileWidth);
            ty = initial_y + each_y * ((i - m_current_page * tiles_per_page) / m_columns);
        }

        m_song_tiles[i].SetX(tx);
        m_song_tiles[i].SetY(ty);

        m_song_tiles[i].SetVisible(true);
    }
}

// Songs have to be read to know their running time, so only
// the visible ones are, one per frame
void SongLibState::LoadNextDuration() {

    // path -> (modification time, text)
    static map<string, pair<time_t, string> > known;

    for (size_t i = 0; i < m_song_tiles.size(); i++) {
        if (!m_song_tiles[i].NeedsDuration())
            continue;

        const string path = m_song_tiles[i].GetPath();
        struct stat st;
        const time_t modified = (stat(path.c_str(), &st) == 0) ? st.st_mtime : 0;

        pair<time_t, string> &entry = known[path];
        bool read = false;
        if (entry.first != modified) {
            string text;
            try {
                const Midi midi = Midi::ReadFromFile(path);
                if (!midi.Notes().empty()) {
                    Playability::Remember(path, Playability::Find(midi));
                    text = FormatDuration(midi.GetSongLengthInMicroseconds());
                }
            }
            catch (...) {
                // The problem is reported if the song is opened
            }

            entry = make_pair(modified, text);
            read = true;
        }

        m_song_tiles[i].SetDuration(entry.second);
        if (!entry.second.empty()) {
            const Playability::Grade g = Playability::OfFile(path);
            const string grade = Playability::Text(g);
            m_song_tiles[i].SetGrade(grade.empty() ? "No piano part" : grade);
            // Simpler of hard songs, fuller of others. Not of what's made so.
            const int kind = g.level >= Playability::Grade::Hard ? Versions::Simpler
                           : g.level != Playability::Grade::None ? Versions::Fuller : -1;
            m_song_tiles[i].SetVersion(kind >= 0 && !Versions::IsVersion(path) && !m_my_music.empty() &&
                                       !Versions::Exists(path, static_cast<Versions::Kind>(kind)) ? kind : -1);
        }

        if (read)
            return;
    }
}

// Folders are counted in, one per frame, as there may be many songs in them
void SongLibState::LoadNextCount() {
    for (SongTile &tile : m_song_tiles)
        if (tile.NeedsCount()) {
            tile.SetCount(LibrarySearch::CountText(LibrarySearch::CountSongs(tile.GetPath(), m_my_music + "/Sheet Music")));
            return;
        }
}

void SongLibState::StartSample(const string &path) {
    m_message = m_sample.Start(m_state, path);
}

void SongLibState::StopSample() {
    m_sample.Stop(m_state);
}

void SongLibState::Update() {
    SyncTyping();
    if (m_typing && TextInput::Text() != m_query) {
        m_query = TextInput::Text();
        m_focus = -1;
        m_current_page = 0;
        UpdateSongTiles();
    }

    if (MyMusic::HasDrops() && !m_record.IsOpen() && !m_link.IsOpen()) {
        m_profile.Close();
        m_appearance.Close();
        m_network.Close();
        ImportDrops();
        return;
    }

    const vector<string> chosen = FilePicker::Take();
    for (const string &path : chosen)
        MyMusic::QueueDrop(path);
    if (!chosen.empty()) {
        ImportDrops();
        return;
    }

    if (UpdatePanels())
        return;

    // The host of the session opened a song, or Free Play: here too
    string shared;
    if (Ensemble::TakeSong(shared)) {
        StopSample();
        OpenSongScreen(shared);
        return;
    }
    if (Ensemble::TakeJam()) {
        StopSample();
        m_profile.Close();
        m_appearance.Close();
        m_network.Close();
        ChangeState(new FreePlayState(m_state));
        return;
    }

    m_sample.Update(m_state, static_cast<microseconds_t>(GetDeltaMicroseconds()));
    LoadNextDuration();
    LoadNextCount();
    GradeSongs();

    SheetMusic::TakeMessage(m_message);
    bool scores_added = false;
    ScoreImport::TakeMessage(m_message, scores_added);
    if (scores_added && IsInside(m_current_path, m_my_music))
        UpdateSongTiles();
    const bool sheets = SheetMusic::Available();
    for (SongTile &tile : m_song_tiles)
        tile.SetSheet(sheets);
    // A song can go to another device
    const bool share = SharePanel::CanShare();
    for (SongTile &tile : m_song_tiles)
        tile.SetShare(share && ((tile.GetAction() == SongTile::OpensFile && !tile.GetPath().empty()) ||
                                (tile.GetAction() == SongTile::Playlist && !Playlists::Songs(tile.GetName()).empty())));

    MouseInfo mouse = Mouse();

    if (m_skip_next_mouse_up) {
        mouse.released.left = false;
        m_skip_next_mouse_up = false;
    }

    if (m_profile.TakeChanged())
        m_state.base_volume = VolumeSlider::Load();

    m_fullscreen.PlaceInHeader(GetStateWidth());
    if (!m_profile.IsOpen() && !m_appearance.IsOpen() && !m_network.IsOpen())
        m_fullscreen.Update(mouse);
    m_home_button.Update(mouse);
    if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
        m_profile.Close();
        m_appearance.Close();
        m_network.Close();
        GoHome();
        return;
    }

    // Open, it takes every click: one outside closes it
    const bool network_was_open = m_network.IsOpen();
    if (!m_profile.IsOpen() && !m_appearance.IsOpen() && IsKeyPressed(KeyNetwork))
        m_network.Shortcut();
    if (!m_profile.IsOpen() && !m_appearance.IsOpen())
        m_network.Update(mouse, IsKeyPressed(KeyEnter));
    if (network_was_open || m_network.IsOpen()) {
        StopSample();
        if (IsKeyPressed(KeyEscape))
            m_network.Close();
        return;
    }

    const bool appearance_was_open = m_appearance.IsOpen();
    const bool list_was_open = m_appearance.IsOpen() || m_profile.IsOpen();
    if (!m_profile.IsOpen())
        m_appearance.Update(mouse);
    if (!appearance_was_open && !m_appearance.IsOpen())
        m_profile.Update(mouse);

    if (list_was_open || m_appearance.IsOpen() || m_profile.IsOpen()) {
        StopSample();
        const int turn = IsKeyPressed(KeyRight) ? 1 : IsKeyPressed(KeyLeft) ? -1 : 0;

        if (m_profile.IsOpen()) {
            if (IsKeyPressed(KeyEscape)) m_profile.OnEscape();
            else if (IsKeyPressed(KeyEnter)) m_profile.OnEnter();
            if (turn) m_profile.TurnPage(turn);
        }
        else if (m_appearance.IsOpen()) {
            if (IsKeyPressed(KeyEscape)) m_appearance.OnEscape();
            if (turn) m_appearance.TurnPage(turn);
        }
        return;
    }

    m_exit_button.Update(mouse);
    m_song_button.Update(mouse);
    m_progress_button.Update(mouse);
    if (m_search_shown)
        m_search_button.Update(mouse);
    m_playlists_button.Update(mouse);
    m_help_button.Update(mouse);

    if (m_playlists_button.hit && !(m_in_playlists && m_playlist.empty())) {
        m_skip_next_mouse_up = true;
        OpenPlaylists("");
        return;
    }

    // Tab and Shift+Tab go round them
    const int tab = m_searching ? (IsKeyPressed(KeyTab) ? 1 : IsKeyPressed(KeyBackTab) ? -1 : 0) : 0;
    if (tab) {
        m_level = (max(0, m_level) + tab + LevelButtons) % LevelButtons;
        if (m_level == 0)
            m_level = -1;
        m_focus = -1;
        m_current_page = 0;
        UpdateSongTiles();
        return;
    }

    // On to the next length, or the previous one with the right button
    if (m_searching) {
        m_length_button.Update(mouse);
        const bool back = m_length_button.hovering && mouse.released.right;
        if (m_length_button.hit || back) {
            m_length = (m_length + (back ? LengthCount - 1 : 1)) % LengthCount;
            m_skip_next_mouse_up = true;
            m_focus = -1;
            m_current_page = 0;
            UpdateSongTiles();
            return;
        }
    }

    // The same level again is all of them
    for (size_t i = 0; i < m_level_buttons.size(); ++i) {
        m_level_buttons[i].Update(mouse);
        if (!m_level_buttons[i].hit)
            continue;
        const int level = i == 0 || static_cast<int>(i) == m_level ? -1 : static_cast<int>(i);
        m_skip_next_mouse_up = true;
        if (level != m_level) {
            m_level = level;
            m_focus = -1;
            m_current_page = 0;
            UpdateSongTiles();
        }
        return;
    }

    if ((IsKeyPressed(KeySearch) || (m_search_shown && m_search_button.hit)) && !m_searching) {
        m_skip_next_mouse_up = m_search_button.hit;
        StartSearch("");
        return;
    }

    if (m_help_button.hit) {
        ChangeState(new HelpState(m_state));
        return;
    }

    // All the keys
    if (IsKeyPressed(KeyBindings)) {
        ChangeState(new HelpState(m_state, "Keys"));
        return;
    }

    if (m_progress_button.hit || IsKeyPressed(KeyProgress)) {
        ChangeState(new ProgressState(m_state));
        return;
    }

    if (m_state.midi && (m_song_button.hit || IsKeyPressed(KeySong))) {
        ChangeState(new TrackSelectionState(m_state));
        return;
    }

    // On Android the back gesture arrives as Escape; from the home screen it
    // leaves the app, as Android expects (within the app it goes back a screen)
    bool back_out = false;
#ifdef __ANDROID__
    back_out = IsHome() && IsKeyPressed(KeyEscape);
#endif
    if (m_exit_button.hit || back_out) {
        StopSample();
        delete m_state.midi_out;
        m_state.midi_out = 0;

        delete m_state.midi_in;
        m_state.midi_in = 0;

        delete m_state.midi;
        m_state.midi = 0;

        Compatible::GracefulShutdown();
        return;
    }

    // The arrows go from tile to tile once one is chosen, and Enter opens it
    if (m_focus >= static_cast<int>(m_song_tiles.size()))
        m_focus = -1;
    const bool focused = m_focus >= 0;
    // Left and Right are for the words, while searching
    const int row = m_searching ? 1 : m_columns;
    if (IsKeyPressed(KeyDown) || (m_searching && !focused && IsKeyPressed(KeyEnter)))
        MoveFocus(focused ? row : 0);
    else if (IsKeyPressed(KeyUp))
        MoveFocus(focused ? -row : 0);
    else if (focused && IsKeyPressed(KeyRight))
        MoveFocus(1);
    else if (focused && IsKeyPressed(KeyLeft))
        MoveFocus(-1);
    // A page, to the same place on it
    else if (focused && IsKeyPressed(KeyForward) && m_current_page + 1 < m_page_count)
        MoveFocus(m_tiles_per_page);
    else if (focused && IsKeyPressed(KeyBackward) && m_current_page > 0)
        MoveFocus(-m_tiles_per_page);
    else if (focused && IsKeyPressed(KeyEnter) && m_song_tiles[m_focus].IsVisible()) {
        OpenTile(m_focus, true);
        return;
    }

    if (m_current_page + 1 < m_page_count) {
        m_next_page_button.Update(mouse);

        if ((!focused && (IsKeyPressed(KeyRight) || IsKeyPressed(KeyForward))) || m_next_page_button.hit) {
            m_current_page++;
            StopSample();
            UpdateSongTilesPage();
        }
    }

    if (m_current_page > 0) {
        m_prev_page_button.Update(mouse);

        if ((!focused && (IsKeyPressed(KeyLeft) || IsKeyPressed(KeyBackward))) || m_prev_page_button.hit) {
            m_current_page--;
            StopSample();
            UpdateSongTilesPage();
        }
    }

    // Turned with the buttons, it stays on the page
    if (m_focus >= 0 && !m_song_tiles[m_focus].IsVisible())
        m_focus = -1;

    string path_title = PathTitle();
    if (path_title.length() > 0) {
        m_path_up_button.Update(mouse);

        if (m_in_playlists && (IsKeyPressed(KeyEscape) || m_path_up_button.hit)) {
            m_skip_next_mouse_up = true;
            const string left = m_playlist;
            const bool by_key = focused || !m_path_up_button.hit;
            if (left.empty())
                OpenFolder(m_current_path);
            else
                OpenPlaylists("");
            // On what was left, if it was by the keys
            for (size_t i = 0; by_key && i < m_song_tiles.size(); ++i)
                if (left.empty() ? m_song_tiles[i].GetAction() == SongTile::Playlists
                                 : m_song_tiles[i].GetAction() == SongTile::Playlist && m_song_tiles[i].GetName() == left) {
                    m_focus = static_cast<int>(i);
                    m_current_page = m_focus / m_tiles_per_page;
                    UpdateSongTilesPage();
                }
            return;
        }
        if (m_searching && (IsKeyPressed(KeyEscape) || m_path_up_button.hit)) {
            m_skip_next_mouse_up = true;
            m_current_page = 0;
            EndSearch();
            OpenFolder(m_current_path);
            // On Search, if it was by the keys
            for (size_t i = 0; (focused || !m_path_up_button.hit) && i < m_song_tiles.size(); ++i)
                if (m_song_tiles[i].GetAction() == SongTile::Search) {
                    m_focus = static_cast<int>(i);
                    m_current_page = m_focus / m_tiles_per_page;
                    UpdateSongTilesPage();
                }
            return;
        }
        if (IsKeyPressed(KeyEscape) || m_path_up_button.hit) {
            m_skip_next_mouse_up = true;
            m_current_page = 0;
            const string left = m_current_path;
            const bool by_key = focused || !m_path_up_button.hit;
            GoUpDirectory();
            // On the folder that was left, if it was by the keys
            for (size_t i = 0; by_key && i < m_song_tiles.size(); ++i)
                if (m_song_tiles[i].GetPath() == left) {
                    m_focus = static_cast<int>(i);
                    m_current_page = m_focus / m_tiles_per_page;
                    UpdateSongTilesPage();
                }
        }
    }

    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        MouseInfo tile_mouse(mouse);
        tile_mouse.x -= m_song_tiles[i].GetX();
        tile_mouse.y -= m_song_tiles[i].GetY();
        m_song_tiles[i].Update(tile_mouse);
    }

    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        if(m_song_tiles[i].IsVisible() && m_song_tiles[i].WholeTile().hit) {

            if (m_song_tiles[i].HasOutside() && m_song_tiles[i].ButtonOutside().hit) {
                m_message = SheetMusic::Open(m_song_tiles[i].GetPath()) ? "Opened in the file manager"
                                                                        : "The file manager couldn't be opened";
                return;
            }

            if (m_song_tiles[i].GetAction() == SongTile::Playlist && m_song_tiles[i].ButtonExport().hit) {
                string folder;
                const string why = Playlists::Export(m_song_tiles[i].GetName(), folder);
                m_message = !why.empty() ? why
                          : SheetMusic::Open(folder) ? "Exported to " + folder
                          : "Exported to " + folder + ", but the file manager couldn't be opened";
                return;
            }

            if (m_song_tiles[i].GetAction() == SongTile::Playlist && m_song_tiles[i].ButtonShare().hit) {
                StopSample();
                m_skip_next_mouse_up = true;
                m_share.OpenPlaylist(m_song_tiles[i].GetName(), Playlists::Songs(m_song_tiles[i].GetName()));
                return;
            }

            if (m_song_tiles[i].GetAction() == SongTile::Playlist && m_song_tiles[i].ButtonPlay().hit) {
                const vector<string> songs = Playlists::Songs(m_song_tiles[i].GetName());
                if (songs.empty())
                    m_message = "The playlist " + m_song_tiles[i].GetName() + " has no songs";
                else
                    PlayPlaylist(m_song_tiles[i].GetName(), songs.front());
                return;
            }

            if (m_song_tiles[i].GetList() != SongTile::NoList && m_song_tiles[i].ButtonList().hit) {
                ListButton(i);
                return;
            }

            if (m_song_tiles[i].ButtonRename().hit) {
                StopSample();
                m_rename.Open(m_song_tiles[i].GetPath());
                return;
            }

            if (m_song_tiles[i].ButtonMatch().hit) {
                StopSample();
                m_skip_next_mouse_up = true;
                m_match = m_song_tiles[i].GetPath();
                m_songs.Open(vector<string>(1, m_match));
                m_songs.BeginMatching();
                return;
            }

            if (m_song_tiles[i].ButtonVersion().hit) {
                const string path = m_song_tiles[i].GetPath();
                MakeVersion(path, m_song_tiles[i].VersionKind());
                return;
            }

            if (m_song_tiles[i].GetAction() == SongTile::OpensFile && !m_song_tiles[i].GetPath().empty() &&
                m_song_tiles[i].ButtonPlay().hit) {
                // A copy, since opening it may replace the tiles
                const string path = m_song_tiles[i].GetPath();
                if (m_in_playlists && !m_playlist.empty())
                    PlayPlaylist(m_playlist, path);
                else
                    PlaySong(path);
                return;
            }

            if (m_song_tiles[i].ButtonShare().hit) {
                StopSample();
                m_share.Open(m_song_tiles[i].GetPath(), MyMusic::NameOf(m_song_tiles[i].GetPath()));
                return;
            }

            if (m_song_tiles[i].ButtonSheet().hit) {
                MakeSheetMusic(m_song_tiles[i].GetPath());
                return;
            }

            if (m_song_tiles[i].GetAction() == SongTile::OpensFile && !m_song_tiles[i].GetPath().empty() &&
                m_song_tiles[i].ButtonSample().hit) {
                const string path = m_song_tiles[i].GetPath();
                if (m_sample.IsPlaying(path))
                    StopSample();
                else
                    StartSample(path);
                return;
            }

            m_focus = -1;
            OpenTile(i, false);
            return;
        }
    }
}

bool SongLibState::OpenTile(size_t i, bool by_key) {
    // Looked for again, in case it was installed meanwhile
    SongTile &tile = m_song_tiles[i];
    const SongTile::Action action = tile.GetAction();
    if (action == SongTile::AddMusic || action == SongTile::RecordAudio || action == SongTile::AddLink) {
        string needs, why;
        const bool unavailable = Unavailable(action, tile.GetName(), needs, why);
        tile.SetUnavailable(needs, why);
        // Files can still be dropped, and what else is missing is told
        if (unavailable && action == SongTile::AddMusic) {
            AddMusic();
            return true;
        }
        if (unavailable) {
            m_message = why;
            return true;
        }
    }

    switch (m_song_tiles[i].GetAction()) {
    case SongTile::AddMusic:
        AddMusic();
        return true;
    case SongTile::RecordAudio:
        StopSample();
        m_skip_next_mouse_up = !by_key;
        m_record.Open();
        return true;
    case SongTile::AddLink:
        StopSample();
        m_skip_next_mouse_up = !by_key;
        m_link.Open();
        return true;
    case SongTile::ShowUploads:
        ChangeState(new UploadsState(m_state));
        return true;
    case SongTile::Search:
        m_skip_next_mouse_up = !by_key;
        StartSearch("");
        return true;
    case SongTile::Playlists:
    case SongTile::Playlist: {
        m_skip_next_mouse_up = !by_key;
        const string name = m_song_tiles[i].GetAction() == SongTile::Playlist ? m_song_tiles[i].GetName() : "";
        OpenPlaylists(name);
        if (by_key && !m_song_tiles.empty())
            m_focus = 0;
        return true;
    }
    default:
        break;
    }

    // Free Play has no path
    if (m_song_tiles[i].GetPath().empty()) {
        ChangeState(new FreePlayState(m_state));
        return true;
    }

    // A copy, since opening it replaces the tiles
    const string path = m_song_tiles[i].GetPath();
    if (m_song_tiles[i].IsDir()) {
        m_skip_next_mouse_up = !by_key;
        OpenFolder(path);
        // Its first one is chosen, to go on with the keys
        if (by_key && !m_song_tiles.empty())
            m_focus = 0;
    }
    else
        OpenSongScreen(path);
    return true;
}

void SongLibState::MoveFocus(int by) {
    if (m_song_tiles.empty())
        return;
    // The first one of the page, if none was chosen
    if (m_focus < 0)
        m_focus = min(static_cast<int>(m_song_tiles.size()) - 1, m_current_page * m_tiles_per_page);
    else
        m_focus = max(0, min(static_cast<int>(m_song_tiles.size()) - 1, m_focus + by));
    if (m_focus / m_tiles_per_page != m_current_page) {
        m_current_page = m_focus / m_tiles_per_page;
        StopSample();
        UpdateSongTilesPage();
    }
}

void SongLibState::OpenFolder(const string &path) {
    if (m_searching)
        EndSearch();
    m_in_playlists = false;
    m_playlist = "";
    m_message = "";
    m_focus = -1;
    m_current_page = 0;
    m_current_path = path;
    UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
    UpdateSongTiles();
}

void SongLibState::GoHome() {
    OpenFolder(m_base_path);
}

void SongLibState::GoUpDirectory() {
    const bool top = m_current_path == m_my_music ||
        (!IsInside(m_current_path, m_my_music) && !IsInside(m_current_path, m_base_path));

    OpenFolder(top ? m_base_path : m_current_path.substr(0, m_current_path.find_last_of('/')));
}

// Of one thing that was dropped, without the scores in it. Each of those is told by itself.
static void TellUploads(const string &path, const MyMusic::Result &r, const string &music) {
    const string name = path.substr(path.find_last_of('/') + 1);
    const int count = r.added + r.already_there + r.failed;
    if (count == 0 && (!r.scores.empty() || !r.again.empty()))
        return;

    MyMusic::Result counts;
    counts.Join(r);
    const Uploads::Status status = r.added > 0 ? Uploads::Added : r.already_there > 0 ? Uploads::AlreadyThere : Uploads::Failed;
    if (MyMusic::IsDirectory(path)) {
        const string folder = music + "/" + name;
        Uploads::Add(name, status, counts.Message(), MyMusic::IsDirectory(folder) ? vector<string>(1, folder) : vector<string>());
    }
    else
        Uploads::Add(name, status, status == Uploads::Failed ? "It isn't a song, score, photo or recording that can be used." : "", r.songs);
}

void SongLibState::ImportDrops() {
    const vector<string> drops = MyMusic::TakeDrops();
    m_rename.Close();

    if (m_my_music.empty()) {
        m_message = "The music folder can't be used";
        return;
    }

    MyMusic::Result result;
    for (size_t i = 0; i < drops.size(); i++) {
        MyMusic::Result one;
        MyMusic::Import(drops[i], m_my_music, one);
        TellUploads(drops[i], one, m_my_music);
        result.Join(one);
        result.scores.insert(result.scores.end(), one.scores.begin(), one.scores.end());
        result.again.insert(result.again.end(), one.again.begin(), one.again.end());
    }

    // Songs of My Music, to make something else of
    if (!result.again.empty()) {
        if (m_songs.IsOpen()) {
            vector<string> songs = m_songs.songs;
            songs.insert(songs.end(), result.again.begin(), result.again.end());
            m_songs.Open(songs);
        }
        else if (AnyPanelOpen())
            m_message = "Drop those songs again once this is answered";
        else {
            StopSample();
            m_skip_next_mouse_up = true;
            m_songs.Open(result.again);
        }
        if (result.scores.empty() && result.added + result.already_there + result.failed == 0)
            return;
    }

    // The recording a song is matched to
    if (!m_match.empty() && any_of(result.scores.begin(), result.scores.end(), [](const MyMusic::Score &s) { return s.audio; })) {
        StartMatching(result);
        return;
    }

    // Show what was added
    if (result.added > 0 || !result.scores.empty())
        OpenFolder(m_my_music);

    // The scores take a while, and tell how it went when they're done
    if (result.scores.empty())
        m_message = result.Message();
    else if (m_missing.IsOpen() && m_missing.IsForDropped()) {
        m_missing.dropped.Join(result);
        m_missing.dropped.scores.insert(m_missing.dropped.scores.end(), result.scores.begin(), result.scores.end());
    }
    else if (m_audio.IsOpen()) {
        m_audio.dropped.Join(result);
        m_audio.dropped.scores.insert(m_audio.dropped.scores.end(), result.scores.begin(), result.scores.end());
    }
    else if (MissingPanel::IsNeeded(result.scores))
        m_missing.Open(result);
    else
        StartImport(result);
}

void SongLibState::StartImport(const MyMusic::Result &result) {
    const bool audio = any_of(result.scores.begin(), result.scores.end(), [](const MyMusic::Score &s) { return s.audio; });
    if (audio && !AudioScan::Program().empty()) {
        StopSample();
        m_audio.Open(result);
    }
    else
        ScoreImport::Start(result);
}

// Those that are missing are told first
void SongLibState::AddMusic() {
    StopSample();
    // If the file picker works, open it straight away. Missing tools are shown
    // per-file after import, so the panel doesn't block the picker.
    if (FilePicker::Available()) {
        ChooseFiles();
        return;
    }
    if (MissingPanel::IsNeeded(true, true, true))
        m_missing.Open();
    else
        ChooseFiles();
}

void SongLibState::ChooseFiles() {
    const char *home = getenv("HOME");
    m_message = FilePicker::Start(home ? home : "/") ? "Choose files in the other window, or drop some onto this one"
                                                     : "Drop files onto this window, as there's no zenity or kdialog to choose them";
}

// Whether one of them covers the library
bool SongLibState::UpdatePanels() {
    MouseInfo mouse = Mouse();

    // Sending a song, or one that came: over everything else
    // Home closes the share panel and also navigates home; Escape only closes it
    const bool sharing = m_share.IsOpen();
    if (sharing && (IsKeyPressed(KeyHome) || IsKeyPressed(KeyEscape)))
        m_share.Close();
    m_share.Update(mouse, GetStateWidth(), GetStateHeight(), IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape));
    string opened;
    if (m_share.TakeOpened(opened)) {
        OpenSongScreen(opened);
        return true;
    }
    if (m_share.IsOpen() || (sharing && IsKeyPressed(KeyEscape)))
        return true;
    if (sharing && IsKeyPressed(KeyHome)) {
        ChangeState(new SongLibState(m_state, true));
        return true;
    }
    if (m_skip_next_mouse_up && AnyPanelOpen()) {
        mouse.released.left = false;
        m_skip_next_mouse_up = false;
    }

    if (m_playlist_panel.IsOpen()) {
        m_home_button.Update(mouse);
        const bool away = IsKeyPressed(KeyHome) || m_home_button.Hit();
        if (m_playlist_panel.Update(mouse, IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape) || away, GetStateWidth(), GetStateHeight()))
            m_message = "Added to " + m_playlist_panel.Added();
        return true;
    }

    if (m_rename.IsOpen()) {
        if (m_rename.Update(mouse, IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape), GetStateWidth(), GetStateHeight()))
            Renamed(m_rename.From(), m_rename.To());
        return true;
    }

    if (m_record.IsOpen()) {
        m_home_button.Update(mouse);
        const bool away = IsKeyPressed(KeyHome) || m_home_button.Hit();
        if (m_record.Update(mouse, IsKeyPressed(KeyEscape) || away, GetStateWidth(), GetStateHeight()) == RecordPanel::Recorded)
            MyMusic::QueueDrop(m_record.Path());
        return true;
    }

    if (m_link.IsOpen()) {
        m_home_button.Update(mouse);
        const bool away = IsKeyPressed(KeyHome) || m_home_button.Hit();
        if (m_link.Update(mouse, IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape) || away, GetStateWidth(), GetStateHeight()) == LinkPanel::Taken)
            MyMusic::QueueDrop(m_link.Path());
        return true;
    }

    // Recordings are asked about first
    if (m_songs.IsOpen() && !m_audio.IsOpen() && !m_missing.IsOpen()) {
        m_home_button.Update(mouse);
        SongPanel::Answer answer = m_songs.Update(mouse, GetStateWidth(), GetStateHeight());
        if (IsKeyPressed(KeyEscape) || IsKeyPressed(KeyHome) || m_home_button.Hit())
            answer = SongPanel::Cancel;
        if (answer == SongPanel::Simpler || answer == SongPanel::Fuller) {
            const vector<string> songs = m_songs.songs;
            m_songs.Close();
            const Versions::Kind kind = answer == SongPanel::Fuller ? Versions::Fuller : Versions::Simpler;
            for (const string &song : songs)
                MakeVersion(song, kind);
            if (songs.size() > 1)
                m_message = STRING("Made " << (kind == Versions::Fuller ? "fuller" : "simpler") << " versions of " << songs.size() << " songs. See Uploads.");
        }
        else if (answer == SongPanel::Piano) {
            const MyMusic::Result result = m_songs.Recordings();
            m_songs.Close();
            if (!result.scores.empty())
                ScoreImport::Start(result);
        }
        else if (answer == SongPanel::Match) {
            m_match = m_songs.songs[0];
            m_songs.BeginMatching();
        }
        else if (answer == SongPanel::MatchFile)
            ChooseFiles();
        else if (answer == SongPanel::MatchRecord)
            m_record.Open();
        else if (answer == SongPanel::MatchLink)
            m_link.Open();
        else if (answer == SongPanel::MatchKept) {
            MyMusic::Result result;
            MyMusic::Score recording;
            if (MyMusic::RecordingOf(m_match, recording))
                result.scores.push_back(recording);
            StartMatching(result);
        }
        else if (answer == SongPanel::Cancel) {
            m_songs.Close();
            m_match = "";
        }
        return true;
    }

    if (m_audio.IsOpen()) {
        m_home_button.Update(mouse);
        AudioPanel::Answer answer = m_audio.Update(mouse, GetStateWidth(), GetStateHeight());
        if (IsKeyPressed(KeyEscape) || IsKeyPressed(KeyHome) || m_home_button.Hit())
            answer = AudioPanel::Cancel;
        if (answer != AudioPanel::None) {
            m_audio.Close();
            const MyMusic::Result result = AudioPanel::Answered(m_audio.dropped, answer);
            // It holds files open
            m_audio.dropped = MyMusic::Result();
            if (!result.scores.empty())
                ScoreImport::Start(result);
            else if (result.added + result.already_there + result.failed > 0)
                m_message = result.Message();
        }
        return true;
    }

    if (!m_missing.IsOpen())
        return false;

    m_home_button.Update(mouse);
    MissingPanel::Answer answer = m_missing.Update(mouse, GetStateWidth(), GetStateHeight());
    if (IsKeyPressed(KeyEscape) || IsKeyPressed(KeyHome) || m_home_button.Hit())
        answer = MissingPanel::Cancel;
    if (answer == MissingPanel::None)
        return true;

    m_missing.Close();
    // What was dropped is kept in the uploads, whether or not it can be added
    if (m_missing.IsForDropped())
    {
        const MyMusic::Result result = m_missing.dropped;
        m_missing.dropped = MyMusic::Result();
        StartImport(result);
    }
    else if (answer == MissingPanel::Continue)
        ChooseFiles();
    return true;
}

void SongLibState::Renamed(const string &from, const string &to) {
    const string before = FileSelector::TrimFilename(from), after = FileSelector::TrimFilename(to);
    if (m_state.midi && m_state.song_title == before && !MyMusic::IsDirectory(to))
        m_state.song_title = after;
    if (m_state.song_path == from)
        m_state.song_path = to;
    UpdateSongTiles();
    m_message = from == to ? "" : "Renamed to " + MyMusic::NameOf(to);
}

Midi *SongLibState::ReadSong(const string &path) {
    Midi *midi = 0;

    try {
        midi = new Midi(Midi::ReadFromFile(path.c_str()));
        // The instruments chosen for a song of the game
        SongInstrument::ApplyRemembered(*midi);
    }

    catch (const MidiError &e) {
        string wrapped_description = STRING("Problem while loading file: " <<
                                            path.c_str() <<
                                            "\n") + e.GetErrorDescription();

        Compatible::ShowError(wrapped_description);

        midi = 0;
    }

    return midi;
}

void SongLibState::UseSong(SharedState &state, Midi *midi, const string &path) {
    // A section that wasn't left is still there when its song is opened again
    const string song_id = Progress::SongId(midi->Notes());
    const bool same_song = state.midi && Progress::SongId(state.midi->Notes()) == song_id;
    if (!same_song || !state.section.active)
        state.section = Section();

    state.midi = midi;

    // The modes chosen for another song's tracks don't apply
    state.track_properties.clear();
    state.song_title = FileSelector::TrimFilename(path.c_str());
    state.song_path = path;
    state.from_learn = false;
    state.song_drill = Progress::DrillType(path);

    // For Progress to play it again
    SongPaths::Remember(song_id, path);
}

void SongLibState::MakeSheetMusic(const string &path) {
    try {
        // With the hands as they were last split
        Midi midi = Midi::ReadFromFile(path);
        TrackStore::LoadSplit(midi);
        const vector<bool> tracks = SheetTracks::Choose(midi, TrackStore::Load(midi, true), SheetTracks::All());
        m_message = SheetMusic::Make(Notation::FromMidi(midi, FileSelector::TrimFilename(path), tracks));
    }
    catch (const MidiError &) {
        m_message = "This song can't be read";
    }
}

bool SongLibState::OpenSong(SharedState &state, const string &path) {
    Midi *midi = ReadSong(path);
    if (midi)
        UseSong(state, midi, path);
    return midi != nullptr;
}

void SongLibState::OpenSongScreen(string path) {
    if (OpenSong(m_state, path))
        ChangeState(new TrackSelectionState(m_state));
}

bool SongLibState::PlayNext(SharedState &state) {
    Midi *old = state.midi;
    while (!state.queue.empty()) {
        const string path = state.queue.front();
        state.queue.erase(state.queue.begin());
        if (StartSong(state, path)) {
            delete old;
            return true;
        }
    }
    return false;
}

void SongLibState::PlayPlaylist(const string &name, const string &first) {
    const vector<string> songs = Playlists::Songs(name);
    const auto at = find(songs.begin(), songs.end(), first);
    if (at == songs.end())
        return;
    m_state.queue.assign(at + 1, songs.end());
    m_state.queue_name = name;
    PlaySong(first);
}

bool SongLibState::StartSong(SharedState &state, const string &path) {
    Midi *midi = ReadSong(path);
    if (!midi)
        return false;

    Devices::UseLastDevices(state);

    TrackStore::LoadSplit(*midi);
    const vector<Track::Properties> tracks = TrackStore::Load(*midi, TrackStore::HasPiano(state.midi_in));

    UseSong(state, midi, path);
    state.track_properties = tracks;
    state.from_library = true;
    return true;
}

void SongLibState::PlaySong(const string &path) {
    m_message = "";
    StopSample();
    if (StartSong(m_state, path))
        ChangeState(new PlayingState(m_state));
}

void SongLibState::StartMatching(MyMusic::Result result) {
    const string song = m_match;
    m_match = "";
    m_songs.Close();
    // Beside the song, by its name
    bool first = true;
    for (MyMusic::Score &s : result.scores)
        if (s.audio) {
            s.follow = song;
            s.name = MyMusic::NameOf(song) + (first ? " (as played)" : STRING(" (as played, " << MyMusic::NameOf(s.source) << ")"));
            s.folder = song.substr(0, song.find_last_of('/'));
            first = false;
        }
    if (result.scores.empty()) {
        m_message = "Its recording can't be read";
        return;
    }
    ScoreImport::Start(result);
}

bool SongLibState::AnyPanelOpen() const {
    // The share panel is an overlay, like appearance and network: it's drawn by
    // itself over the library, not through the dispatch below, and handled at
    // the top of UpdatePanels. Listing it here would make Draw fall through to
    // m_missing.Draw, showing the "Something is missing" panel instead.
    return m_missing.IsOpen() || m_rename.IsOpen() || m_audio.IsOpen() || m_songs.IsOpen() ||
           m_record.IsOpen() || m_link.IsOpen() || m_playlist_panel.IsOpen();
}

void SongLibState::MakeVersion(const string &path, int kind) {
    StopSample();
    MyMusic::Result result;
    const string why = Versions::Add(path, result, static_cast<Versions::Kind>(kind));
    const string name = MyMusic::NameOf(path);
    if (!why.empty()) {
        m_message = name + ": " + why;
        return;
    }

    // Made once, and only that is kept
    if (result.added > 0)
        Uploads::Add(name + ".mid", Uploads::Added, "", result.songs, kind == Versions::Fuller ? Uploads::Fuller : Uploads::Simpler);
    const string easy = result.songs.empty() ? "" : result.songs[0];
    const bool here = easy.substr(0, easy.find_last_of('/')) == m_current_path;
    m_message = (result.added > 0 ? "Added " : "Already there: ") + MyMusic::NameOf(easy) + (here ? "" : ", in My Music");
    if (here)
        UpdateSongTiles();
}

string SongLibState::SearchEmptyText() const {
    const bool words = m_query.find_first_not_of(' ') != string::npos;
    if (!Filtered())
        return words ? "No song has all of those words." : "Type words of a song's name, or of its folders, or choose how hard.";

    if (m_graded < m_all_songs.size())
        return STRING("Finding how hard and long songs are... " << m_graded << " of " << m_all_songs.size());

    // "easy and over 1 min"
    string name = m_level < 0 ? "" : Playability::Name(static_cast<Playability::Grade::Level>(m_level));
    string length = m_length == 0 ? "" : LengthText();
    if (!length.empty())
        length[0] = 'o';
    const string what = name.empty() ? length : length.empty() ? name : name + " and " + length;
    string said = what;
    said[0] = static_cast<char>(tolower(static_cast<unsigned char>(said[0])));
    return words ? "No song that's " + said + " has all of those words." : "No song is " + said + ".";
}

void SongLibState::Draw(Renderer &renderer) const {

    if (AnyPanelOpen()) {
        Header::DrawLogo(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true));
        m_home_button.Draw(renderer);
        if (m_playlist_panel.IsOpen())
            m_playlist_panel.Draw(renderer, GetStateWidth(), GetStateHeight());
        else if (m_rename.IsOpen())
            m_rename.Draw(renderer, GetStateWidth(), GetStateHeight());
        else if (m_record.IsOpen())
            m_record.Draw(renderer, GetStateWidth(), GetStateHeight());
        else if (m_link.IsOpen())
            m_link.Draw(renderer, GetStateWidth(), GetStateHeight());
        else if (m_songs.IsOpen() && !m_audio.IsOpen() && !m_missing.IsOpen())
            m_songs.Draw(renderer, GetStateWidth(), GetStateHeight());
        else if (m_audio.IsOpen())
            m_audio.Draw(renderer, GetStateWidth(), GetStateHeight());
        else
            m_missing.Draw(renderer, GetStateWidth(), GetStateHeight());
        return;
    }

    if (m_profile.IsOpen()) {
        m_profile.DrawList(renderer);
        m_home_button.Draw(renderer);
        Header::DrawLogo(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true));
        return;
    }

    if (m_appearance.IsFontListOpen()) {
        m_appearance.DrawFontList(renderer);
        m_home_button.Draw(renderer);
        Header::DrawLogo(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true));
        return;
    }

    Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
    m_appearance.Draw(renderer);
    m_profile.Draw(renderer);
    m_fullscreen.Draw(renderer);
    m_network.Draw(renderer);
    m_home_button.Draw(renderer);

    Layout::DrawIconButton(renderer, m_path_up_button, Layout::IconBack, "Back", false, !PathTitle().empty());
    Layout::DrawIconButton(renderer, m_exit_button, Layout::IconExit, "");
    Layout::DrawIconButton(renderer, m_progress_button, Layout::IconProgress, "Progress");
    Layout::DrawIconButton(renderer, m_help_button, Layout::IconHelp, "Help");
    if (m_search_shown)
        Layout::DrawIconButton(renderer, m_search_button, Layout::IconSearch, "Search", m_searching);
    Layout::DrawIconButton(renderer, m_playlists_button, Layout::IconPlaylist, "Playlists", m_in_playlists);
    if (m_state.midi)
        Layout::DrawIconButton(renderer, m_song_button, Layout::IconSong, "Current Song");

    if (m_page_count > 1 && m_page_arrows) {
        // Disabled ones are empty
        if (m_current_page > 0)
            Layout::DrawArrowButton(renderer, m_prev_page_button, false);
        else
            Layout::DrawButtonBox(renderer, m_prev_page_button, false, false);
        if (m_current_page + 1 < m_page_count)
            Layout::DrawArrowButton(renderer, m_next_page_button, true);
        else
            Layout::DrawButtonBox(renderer, m_next_page_button, false, false);
    }
    else if (m_page_count > 1) {
        Layout::DrawIconButton(renderer, m_prev_page_button, Layout::IconPrevious, "Previous", false, m_current_page > 0);
        Layout::DrawIconButton(renderer, m_next_page_button, Layout::IconNext, "Next", false, m_current_page + 1 < m_page_count);
    }

    // Between the buttons, however many there are
    const int message_left = (m_state.midi ? m_song_button : m_playlists_button).x + Layout::BottomButtonWidth + 12;
    const int message_right = m_prev_page_button.x - 12;
    int message_size = 14;
    while (message_size > 9 && TextWriter::Width(m_message, message_size) > message_right - message_left)
        --message_size;
    // Or above them, if they leave too little space
    const bool fits = TextWriter::Width(m_message, message_size) <= message_right - message_left;
    TextWriter message(fits ? (message_left + message_right) / 2 : GetStateWidth() / 2,
                       GetStateHeight() - Layout::BottomInset() - (fits ? Layout::ScreenMarginY/2 + 9 : Layout::ScreenMarginY + 20),
                       renderer, true, fits ? message_size : 14);
    message << m_message;

    const bool mine = IsInside(m_current_path, m_my_music);
    if (m_song_tiles.size() <= (m_current_path == m_my_music && !m_searching && !m_in_playlists ? 2u : 0u)) {
        TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2 - 20, renderer, true, Layout::ButtonFontSize);
        empty << (m_in_playlists ? (m_playlist.empty() ? "No playlists yet. Search for songs, and Add them to one."
                                                       : "This playlist is empty. Search for songs, and Add them.")
                  : m_searching ? SearchEmptyText()
                  : mine ? "Drop MIDI files, scores or folders onto this window to add them." : "There are no songs here.");

        if (mine && !m_searching && !m_in_playlists) {
            TextWriter where(GetStateWidth() / 2, GetStateHeight() / 2 + 10, renderer, true, 14);
            where << Text("Or copy them to " + m_my_music, Gray);
        }
    }

    Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             GetStateHeight() - Layout::ScreenMarginY);
    Layout::DrawVersion(renderer, GetStateWidth(), GetStateHeight());

    Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             Layout::ScreenMarginY);

    for (size_t i = 0; i < m_level_buttons.size(); ++i)
        Layout::DrawChoice(renderer, m_level_buttons[i],
                           i == 0 ? "All" : Playability::Name(static_cast<Playability::Grade::Level>(i)),
                           static_cast<int>(i) == max(0, m_level));
    if (m_searching)
        Layout::DrawChoice(renderer, m_length_button, LengthText(), m_length > 0);
    
    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        if(m_song_tiles[i].IsVisible()) {
            renderer.ForceTexture(0);
            m_song_tiles[i].Draw(renderer, m_sample.IsPlaying(m_song_tiles[i].GetPath()), static_cast<int>(i) == m_focus);
        }
    }

    string path_title = PathTitle();
    if (path_title.length() > 0) {
        const int path_x = Header::TextX + 6;
        TextWriter title(path_x, 17, renderer, false, 14);

        // Keep the end of a long path clear of the pickers
        const int path_width = GetStateWidth() - Layout::ScreenMarginX - Header::ControlsWidth - 16 - path_x;
        while (path_title.length() > 4 && TextWriter::Width(path_title, 14) > path_width)
            path_title = ".." + path_title.substr(3);
        title << path_title.c_str();
    }

    m_appearance.DrawPanel(renderer);
    m_network.DrawPanel(renderer);
    m_share.Draw(renderer, GetStateWidth(), GetStateHeight());

    //TextWriter dbg(Layout::ScreenMarginX, GetStateHeight() - Layout::ScreenMarginY * 2, renderer, false, 14);
    //dbg << m_current_page;
}
