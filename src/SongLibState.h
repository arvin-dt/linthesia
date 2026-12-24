// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#ifndef __SONGLIB_STATE_H
#define __SONGLIB_STATE_H

#include "SongSample.h"
#include "SharedState.h"
#include "GameState.h"
#include "SongTile.h"
#include "AppearancePanel.h"
#include "ProfilePanel.h"
#include "NetworkPanel.h"
#include "SharePanel.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "CompatibleSystem.h"
#include "FileSelector.h"
#include "LibraryPanels.h"
#include "LibrarySearch.h"
#include "MenuLayout.h"
#include <sqlite3.h>

#include <memory>
#include <vector>
#include <string>

const int ColumnMargin = Layout::ScreenMarginX * 2;

class SongLibState : public GameState {

public:
    // home: start at the top, rather than in the last folder
    SongLibState(const SharedState &state, bool home = false):
    m_home(home),
    m_state(state){
        m_state.queue.clear();
        m_state.queue_name.clear();
    }

    // Starts the next song of the queue, skipping those that can't be read. False if there's none.
    static bool PlayNext(SharedState &state);

    // Null, after telling the user, if it can't be read
    static Midi *ReadSong(const std::string &path);

    // Makes it the current song
    static void UseSong(SharedState &state, Midi *midi, const std::string &path);

    // Makes it the current song, for its screen. False, after telling the
    // user, if it can't be read.
    static bool OpenSong(SharedState &state, const std::string &path);

    // Ready to be played at once, with the last devices and tracks, like
    // Play beside a song. False, after telling the user, if it can't be read.
    static bool StartSong(SharedState &state, const std::string &path);

protected:
    virtual void Init();
    virtual void Update();
    virtual void Resize();
    virtual void Draw(Renderer &renderer) const;
    virtual void Finish();

private:

    void UpdateSongTiles();
    void OpenSongScreen(string path);
    void PlaySong(const std::string &path);
    void MakeSheetMusic(const std::string &path);

    void UpdateSongTilesPage();
    void LoadNextDuration();
    void LoadNextCount();
    void PlaceControls();

    void StartSample(const std::string &path);
    void StopSample();

    SongSample m_sample;

    void GoUpDirectory();

    int ContentLeft();
    int ContentRight();

    void GoHome();

    // Songs of the whole library, by words typed in the header. Back leaves it.
    void StartSearch(const std::string &query, int level = -1, size_t length = 0);
    void EndSearch();
    void UpdateSearchTiles();
    // Songs are read to know how hard they are, a few in each frame, in the order they're shown
    void GradeSongs();
    // Only songs of a level are found, -1 for all. Chosen with the buttons below the header.
    int m_level = -1;
    size_t m_graded = 0;  // of all the songs
    std::vector<ButtonState> m_level_buttons;
    static int s_level;
    // At least as long, or any length. The button after the levels goes round them.
    size_t m_length = 0;
    ButtonState m_length_button;
    static size_t s_length;
    std::string LengthText() const;
    double MinSeconds() const;
    // A level or a length is chosen
    bool Filtered() const { return m_level >= 0 || m_length > 0; }
    // What's said when nothing is found
    std::string SearchEmptyText() const;
    // Typing is only for the search while nothing covers the library
    void SyncTyping();
    bool m_searching = false;
    bool m_typing = false;
    std::string m_query;
    std::vector<LibrarySearch::Song> m_all_songs;
    // To find it again, after a song that was found
    static bool s_searching;
    static std::string s_query;

    // The playlists, or the songs of one (shared by all profiles). Back leads up from them.
    void OpenPlaylists(const std::string &playlist);
    // Plays a song of a playlist, and the songs after it one by one
    void PlayPlaylist(const std::string &name, const std::string &first);
    void UpdatePlaylistTiles();
    // Add, Remove or Delete, below Play
    void ListButton(size_t tile);
    bool m_in_playlists = false;
    std::string m_playlist;
    std::string m_deleting;  // asked once
    static bool s_in_playlists;
    static std::string s_playlist;
    PlaylistPanel m_playlist_panel;
    void OpenFolder(const std::string &path);
    void ImportDrops();
    void AddMusic();
    void ChooseFiles();
    bool UpdatePanels();
    void Renamed(const std::string &from, const std::string &to);

    // Asks first, if there are recordings that can be read
    void StartImport(const MyMusic::Result &result);

    // Adds another version of a song (see Versions)
    void MakeVersion(const std::string &path, int kind);

    // Makes a song as it's played in recordings, which become songs no other way meanwhile
    void StartMatching(MyMusic::Result result);
    std::string m_match;  // the song
    bool AnyPanelOpen() const;

    MissingPanel m_missing;
    AudioPanel m_audio;
    SongPanel m_songs;
    RecordPanel m_record;
    LinkPanel m_link;
    RenamePanel m_rename;
    bool IsHome() const;
    int FolderColor() const;

    // Where we are, as shown to the user. Empty at home.
    std::string PathTitle() const;

    std::string m_my_music;
    std::string m_message;

    const bool m_home;
    FullscreenButton m_fullscreen;
    HomeButton m_home_button;

    int m_page_count;
    int m_current_page;
    int m_columns;
    int m_tiles_per_page = 1;

    // Chosen with the arrow keys, and opened with Enter. -1 for none: then Left and
    // Right only turn the page.
    int m_focus = -1;
    void MoveFocus(int by);
    // What a click on it does, apart from its buttons. False if it's nothing.
    bool OpenTile(size_t i, bool by_key);

    // A small one, beside Fullscreen
    ButtonState m_exit_button;
    ButtonState m_song_button;
    ButtonState m_path_up_button;
    ButtonState m_progress_button;
    ButtonState m_search_button;
    ButtonState m_playlists_button;
    bool m_search_shown = true;
    bool m_page_arrows = false;  // Previous and Next, if there's little room
    // At the top right, beside the theme
    ButtonState m_help_button;
    ButtonState m_next_page_button;
    ButtonState m_prev_page_button;

    string m_current_path;
    string m_base_path;

    std::vector<SongTile> m_song_tiles;

    SharedState m_state;
    bool m_skip_next_mouse_up = false;

    AppearancePanel m_appearance;
    ProfilePanel m_profile;
    NetworkPanel m_network;
    SharePanel m_share;
};

#endif // __SONGLIB_STATE_H
