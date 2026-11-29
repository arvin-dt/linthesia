// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#include "SongLibState.h"
#include "StringUtil.h"
#include "MyMusic.h"
#include "VolumeSlider.h"

#include <map>
#include <sys/stat.h>
#include "Textures.h"
#include "UserSettings.h"
#include "MenuLayout.h"
#include "TitleState.h"
#include "ProgressState.h"
#include "LinthesiaError.h"

#include "libmidi/Midi.h"

#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

void SongLibState::Init() {

    m_back_button = ButtonState(
        Layout::ScreenMarginX,
        Compatible::GetWindowHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2,
        Layout::ButtonWidth, Layout::ButtonHeight);

    m_base_path = UserSetting::Get(SONG_LIB_PATH_KEY, MUSICDIR);
    m_my_music = MyMusic::Path();

    while (m_base_path.length() > 1 && m_base_path[m_base_path.length() - 1] == '/')
        m_base_path.erase(m_base_path.length() - 1);

    // The library may have been moved or removed
    if (!MyMusic::IsDirectory(m_base_path))
        m_base_path = MUSICDIR;

    m_current_path = UserSetting::Get(SONG_LIB_DIR_SETTINGS_KEY, m_base_path);
    if (m_home || !MyMusic::IsDirectory(m_current_path)) {
        m_current_path = m_base_path;
        UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
    }

    m_current_page = 0;

    UpdateSongTiles();

    m_next_page_button = ButtonState(0, 0, Layout::ButtonWidth, Layout::ButtonHeight);
    m_prev_page_button = ButtonState(0, 0, Layout::ButtonWidth, Layout::ButtonHeight);

    m_appearance.SetCompact();
    m_profile.SetCompact();
    PlaceControls();

    m_path_up_button = ButtonState(Header::BackX, Header::ButtonY, Header::BackWidth, Header::ButtonHeight);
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
    return m_current_path == m_base_path;
}

string SongLibState::PathTitle() const {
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

void SongLibState::UpdateSongTiles() {
    
    m_song_tiles.clear();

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

            m_song_tiles.push_back(SongTile(0, 0, path, FileSelector::TrimFilename(name), is_dir, graphics));
        }
        closedir(dir);
    }

    std::sort(m_song_tiles.begin(),m_song_tiles.end(), songtile_less_than_key());

    if (IsHome() && !m_my_music.empty() && m_my_music != m_base_path)
        m_song_tiles.insert(m_song_tiles.begin(), SongTile(0, 0, m_my_music, "My Music", true, graphics));

    //Assign coordinates for the first time
    Resize();
}

void SongLibState::Resize() {

    UpdateSongTilesPage();

    m_back_button.SetX(Layout::ScreenMarginX);
    m_back_button.SetY(GetStateHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2);

    PlaceControls();
}

void SongLibState::PlaceControls() {
    const int y = GetStateHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2;

    m_next_page_button.SetX(GetStateWidth() - Layout::ScreenMarginX - Layout::ButtonWidth);
    m_next_page_button.SetY(y);
    m_prev_page_button.SetX(m_next_page_button.x - Layout::ButtonWidth - 8);
    m_prev_page_button.SetY(y);
    m_progress_button = ButtonState(Layout::ScreenMarginX + Layout::ButtonWidth + 12, y + 6, 100, 34);

    m_appearance.Resize(GetStateWidth(), GetStateHeight());
    m_profile.Resize(GetStateWidth(), GetStateHeight());
}

void SongLibState::UpdateSongTilesPage() {
    int initial_y = Layout::ScreenMarginY + SongTileHeight / 2;
    int each_y = SongTileHeight + SongTileHeight / 4;

    // Can't we place songs in two columns?
    int max_columns = 2;
    bool slim = GetStateWidth() < ColumnMargin + SongTileWidth * max_columns;
    m_columns = slim ? 1 : max_columns;

    int rows = (GetStateHeight() - initial_y - Layout::ScreenMarginY) / each_y;
    int tiles_per_page = rows * m_columns;
    
    std::vector<SongTile>::size_type tiles_total = m_song_tiles.size();
    m_page_count = (tiles_per_page <= 0 || tiles_total == 0) ? 1 :
        static_cast<int>((tiles_total + tiles_per_page - 1) / tiles_per_page);

    // A bigger window may have fewer pages
    m_current_page = min(m_current_page, m_page_count - 1);

    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        m_song_tiles[i].SetVisible(false);
    }

    for(std::vector<SongTile>::size_type i = m_current_page * tiles_per_page; i < m_song_tiles.size() && i < tiles_per_page * (m_current_page + 1) ; i++) {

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
                if (!midi.Notes().empty())
                    text = FormatDuration(midi.GetSongLengthInMicroseconds());
            }
            catch (...) {
                // The problem is reported if the song is opened
            }

            entry = make_pair(modified, text);
            read = true;
        }

        m_song_tiles[i].SetDuration(entry.second);

        if (read)
            return;
    }
}

void SongLibState::Update() {
    if (MyMusic::HasDrops()) {
        m_profile.Close();
        m_appearance.CloseFontList();
        ImportDrops();
        return;
    }

    LoadNextDuration();

    MouseInfo mouse = Mouse();

    if (m_skip_next_mouse_up) {
        mouse.released.left = false;
        m_skip_next_mouse_up = false;
    }

    if (m_profile.TakeChanged())
        m_state.base_volume = VolumeSlider::Load();

    m_fullscreen.PlaceInHeader(GetStateWidth());
    if (!m_profile.IsOpen() && !m_appearance.IsFontListOpen())
        m_fullscreen.Update(mouse);
    m_home_button.Update(mouse);
    if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
        m_profile.Close();
        m_appearance.CloseFontList();
        GoHome();
        return;
    }

    const bool list_was_open = m_appearance.IsFontListOpen() || m_profile.IsOpen();
    if (!m_profile.IsOpen())
        m_appearance.Update(mouse);
    if (!m_appearance.IsFontListOpen())
        m_profile.Update(mouse);

    if (list_was_open || m_appearance.IsFontListOpen() || m_profile.IsOpen()) {
        const int turn = IsKeyPressed(KeyRight) ? 1 : IsKeyPressed(KeyLeft) ? -1 : 0;

        if (m_profile.IsOpen()) {
            if (IsKeyPressed(KeyEscape)) m_profile.OnEscape();
            else if (IsKeyPressed(KeyEnter)) m_profile.OnEnter();
            if (turn) m_profile.TurnPage(turn);
        }
        else if (m_appearance.IsFontListOpen()) {
            if (IsKeyPressed(KeyEscape)) m_appearance.CloseFontList();
            if (turn) m_appearance.TurnPage(turn);
        }
        return;
    }

    m_back_button.Update(mouse);
    m_progress_button.Update(mouse);

    if (m_progress_button.hit) {
        ChangeState(new ProgressState(m_state));
        return;
    }

    if (IsKeyPressed(KeyEscape) || m_back_button.hit) {
        if (m_state.midi) {
            ChangeState(new TitleState(m_state));
        }
        else {
            delete m_state.midi_out;
            m_state.midi_out = 0;

            delete m_state.midi_in;
            m_state.midi_in = 0;

            delete m_state.midi;
            m_state.midi = 0;

            Compatible::GracefulShutdown();
            return;
        }
    }

    if (m_current_page + 1 < m_page_count) {
        m_next_page_button.Update(mouse);

        if (IsKeyPressed(KeyRight) || m_next_page_button.hit) {
            m_current_page++;
            UpdateSongTilesPage();
        }
    }

    if (m_current_page > 0) {
        m_prev_page_button.Update(mouse);

        if (IsKeyPressed(KeyLeft) || m_prev_page_button.hit) {
            m_current_page--;
            UpdateSongTilesPage();
        }
    }

    string path_title = PathTitle();
    if (path_title.length() > 0) {
        m_path_up_button.Update(mouse);

        if (IsKeyPressed(KeyBackward) || m_path_up_button.hit) {
            m_skip_next_mouse_up = true;
            m_current_page = 0;
            GoUpDirectory();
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

            if (m_song_tiles[i].IsDir()) {
                m_skip_next_mouse_up = true;
                // A copy, since opening it replaces the tiles
                const string path = m_song_tiles[i].GetPath();
                OpenFolder(path);
            }
            else {
                OpenTitleState(m_song_tiles[i].GetPath());
            }

            return;
        }
    }
}

void SongLibState::OpenFolder(const string &path) {
    m_message = "";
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

void SongLibState::ImportDrops() {
    const vector<string> drops = MyMusic::TakeDrops();

    if (m_my_music.empty()) {
        m_message = "The music folder can't be used";
        return;
    }

    MyMusic::Result result;
    for (size_t i = 0; i < drops.size(); i++)
        MyMusic::Import(drops[i], m_my_music, result);

    // Show what was added
    if (result.added > 0)
        OpenFolder(m_my_music);

    m_message = result.Message();
}

void SongLibState::OpenTitleState(string path) {
    Midi *midi = 0;

    try {
        midi = new Midi(Midi::ReadFromFile(path.c_str()));
    }

    catch (const MidiError &e) {
        string wrapped_description = STRING("Problem while loading file: " <<
                                            path.c_str() <<
                                            "\n") + e.GetErrorDescription();

        Compatible::ShowError(wrapped_description);

        midi = 0;
    }

    if (midi) {
        m_state.midi = midi;

        // The modes chosen for another song's tracks don't apply
        m_state.track_properties.clear();
        m_state.song_title = FileSelector::TrimFilename(path.c_str());
        m_state.song_drill = Progress::DrillType(path);
        ChangeState(new TitleState(m_state));
    }
}

void SongLibState::Draw(Renderer &renderer) const {

    if (m_profile.IsOpen()) {
        m_profile.DrawList(renderer);
        m_home_button.Draw(renderer);
        Header::DrawLogo(renderer, GetTexture(TitleLogo, true));
        return;
    }

    if (m_appearance.IsFontListOpen()) {
        m_appearance.DrawFontList(renderer);
        m_home_button.Draw(renderer);
        Header::DrawLogo(renderer, GetTexture(TitleLogo, true));
        return;
    }

    Header::Draw(renderer, GetTexture(TitleLogo, true), GetStateWidth());
    m_appearance.Draw(renderer);
    m_profile.Draw(renderer);
    m_fullscreen.Draw(renderer);
    m_home_button.Draw(renderer);

    Layout::DrawButton(renderer, m_back_button, 
        m_state.midi ? GetTexture(ButtonBackToTitle) : GetTexture(ButtonExit));
    
    if(m_current_page > 0) {
        Layout::DrawButton(renderer, m_prev_page_button, GetTexture(ButtonPageBack));
    }
    if(m_current_page + 1 < m_page_count) {
        Layout::DrawButton(renderer, m_next_page_button, GetTexture(ButtonPageNext));
    }

    // Between the buttons, however many there are
    const int message_left = m_progress_button.x + m_progress_button.w + 12;
    const int message_right = m_prev_page_button.x - 12;
    int message_size = 14;
    while (message_size > 9 && TextWriter::Width(m_message, message_size) > message_right - message_left)
        --message_size;
    // Or above them, if they leave too little space
    const bool fits = TextWriter::Width(m_message, message_size) <= message_right - message_left;
    TextWriter message(fits ? (message_left + message_right) / 2 : GetStateWidth() / 2,
                       GetStateHeight() - (fits ? Layout::ScreenMarginY/2 + 9 : Layout::ScreenMarginY + 20),
                       renderer, true, fits ? message_size : 14);
    message << m_message;

    HomeButton::DrawFrame(renderer, m_progress_button);
    TextWriter progress(m_progress_button.x + m_progress_button.w / 2, m_progress_button.y + 8, renderer, true, 14);
    progress << "Progress";

    if (m_song_tiles.empty()) {
        const bool mine = IsInside(m_current_path, m_my_music);
        TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2 - 20, renderer, true, Layout::ButtonFontSize);
        empty << (mine ? "Drop MIDI files or folders onto this window to add them." : "There are no songs here.");

        if (mine) {
            TextWriter where(GetStateWidth() / 2, GetStateHeight() / 2 + 10, renderer, true, 14);
            where << Text("Or copy them to " + m_my_music, Gray);
        }
    }

    Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             GetStateHeight() - Layout::ScreenMarginY);

    Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             Layout::ScreenMarginY);
    
    for(std::vector<SongTile>::size_type i = 0; i < m_song_tiles.size(); i++) {
        if(m_song_tiles[i].IsVisible()) {
            renderer.ForceTexture(0);
            m_song_tiles[i].Draw(renderer);
        }
    }

    string path_title = PathTitle();
    if (path_title.length() > 0) {
        const int path_x = Header::BackX + Header::BackWidth + 12;
        TextWriter title(path_x, 17, renderer, false, 14);

        // Keep the end of a long path clear of the pickers
        const int path_width = GetStateWidth() - Layout::ScreenMarginX - 390 - 16 - path_x;
        while (path_title.length() > 4 && TextWriter::Width(path_title, 14) > path_width)
            path_title = ".." + path_title.substr(3);
        title << path_title.c_str();

        HomeButton::DrawFrame(renderer, m_path_up_button);
        TextWriter back(m_path_up_button.x + m_path_up_button.w / 2, 16, renderer, true, 14);
        back << "Back";
    }

    //TextWriter dbg(Layout::ScreenMarginX, GetStateHeight() - Layout::ScreenMarginY * 2, renderer, false, 14);
    //dbg << m_current_page;
}
