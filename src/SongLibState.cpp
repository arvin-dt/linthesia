// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#include "SongLibState.h"
#include "StringUtil.h"

#include <map>
#include <sys/stat.h>
#include "Textures.h"
#include "UserSettings.h"
#include "MenuLayout.h"
#include "TitleState.h"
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
    m_current_path = UserSetting::Get(SONG_LIB_DIR_SETTINGS_KEY, MUSICDIR);
    // since it is unconfortable to crash when no file is present, let's test it now
    struct stat st;
    if ( (!stat(m_current_path.c_str(),&st) == 0) || (! st.st_mode & S_IFDIR != 0) ) {
	    m_current_path = m_base_path;
    }

    if (m_home) {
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

    m_home_button = HomeButton(Layout::ScreenMarginX,
        (Layout::ScreenMarginY - Layout::ButtonHeight) / 2,
        Layout::ButtonHeight, Layout::ButtonHeight);

    m_path_up_button = ButtonState(
        Layout::ScreenMarginX + Layout::ButtonHeight + 8,
        (Layout::ScreenMarginY - Layout::ButtonHeight) / 2,
        Layout::ButtonWidth, Layout::ButtonHeight);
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

bool hasEnding (string fullString, string ending) {
    if (fullString.length() >= ending.length()) {
        return (0 == fullString.compare (fullString.length() - ending.length(), ending.length(), ending));
    } else {
        return false;
    }
}

bool isMidiFile(string f) {
    return hasEnding(f, string(".midi")) || hasEnding(f, string(".mid"));
}

string eraseSubstring(string subj, string erase) {
    std::string t = subj;
    std::string s = erase;
    std::string::size_type i = t.find(s);

    if (i != std::string::npos)
        t.erase(i, s.length());
    
    return t;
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

    DIR *dir;
    struct dirent *ent;
    
    if ((dir = opendir (m_current_path.c_str())) != NULL) {

        Tga* song_tile_graphics = GetTexture(EmptyBox);
        Tga* dir_tile_graphics = GetTexture(EmptyBox);

        while ((ent = readdir (dir)) != NULL) {
            string f_name = string(ent->d_name);
            if (f_name.compare(".") != 0 && f_name.compare("..") != 0) {

                if (ent->d_type == DT_DIR || isMidiFile(string(ent->d_name))) {
                    Tga * graphics = ent->d_type == DT_DIR ? dir_tile_graphics : song_tile_graphics;
                    string path = m_current_path + "/" + ent->d_name;
                    string title = string(FileSelector::TrimFilename(ent->d_name));
                    SongTile song_tile = SongTile(0, 0, path, title,
                                        ent->d_type == DT_DIR,
                                        graphics);
                    m_song_tiles.push_back(song_tile);
                }

            }
        }
        closedir (dir);

        std::sort(m_song_tiles.begin(),m_song_tiles.end(), songtile_less_than_key());

        //Assign coordinates for the first time
        Resize();
    }
    else {
        throw LinthesiaError("Can't open dir : " + m_current_path);
    }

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
    LoadNextDuration();

    MouseInfo mouse = Mouse();

    if (m_skip_next_mouse_up) {
        mouse.released.left = false;
        m_skip_next_mouse_up = false;
    }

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

    string path_title = eraseSubstring(m_current_path, m_base_path);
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
                m_current_page = 0;
                m_current_path = m_song_tiles[i].GetPath();
                UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
                UpdateSongTiles();
            }
            else {
                OpenTitleState(m_song_tiles[i].GetPath());
            }

            return;
        }
    }
}

void SongLibState::GoHome() {
    m_current_page = 0;
    m_current_path = m_base_path;
    UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
    UpdateSongTiles();
}

void SongLibState::GoUpDirectory() {
    m_current_path = m_current_path.substr(0, m_current_path.find_last_of("\\/"));
    UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, m_current_path);
    UpdateSongTiles();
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
        ChangeState(new TitleState(m_state));
    }
}

void SongLibState::Draw(Renderer &renderer) const {

    if (m_profile.IsOpen()) {
        m_profile.DrawList(renderer);
        m_home_button.Draw(renderer);
        return;
    }

    if (m_appearance.IsFontListOpen()) {
        m_appearance.DrawFontList(renderer);
        m_home_button.Draw(renderer);
        return;
    }

    m_appearance.Draw(renderer);
    m_profile.Draw(renderer);
    m_home_button.Draw(renderer);

    Layout::DrawButton(renderer, m_back_button, 
        m_state.midi ? GetTexture(ButtonBackToTitle) : GetTexture(ButtonExit));
    
    if(m_current_page > 0) {
        Layout::DrawButton(renderer, m_prev_page_button, GetTexture(ButtonPageBack));
    }
    if(m_current_page + 1 < m_page_count) {
        Layout::DrawButton(renderer, m_next_page_button, GetTexture(ButtonPageNext));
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

    string path_title = eraseSubstring(m_current_path, m_base_path);
    if (path_title.length() > 0) {
        // Draw mode text
        TextWriter title(m_path_up_button.x + Layout::ButtonWidth + 16, Layout::ScreenMarginY / 2 - 6, renderer, false, Layout::ButtonFontSize);

        // Keep the end of a long path clear of the pickers
        const int path_width = GetStateWidth() - Layout::ScreenMarginX - 390 - 16 -
                               (m_path_up_button.x + Layout::ButtonWidth + 16);
        while (path_title.length() > 4 && TextWriter::Width(path_title, Layout::ButtonFontSize) > path_width)
            path_title = ".." + path_title.substr(3);
        title << path_title.c_str();

        Layout::DrawButton(renderer, m_path_up_button, GetTexture(ButtonDirBack));
    }

    //TextWriter dbg(Layout::ScreenMarginX, GetStateHeight() - Layout::ScreenMarginY * 2, renderer, false, 14);
    //dbg << m_current_page;
}
