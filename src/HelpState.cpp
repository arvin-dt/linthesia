// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "HelpState.h"
#include "AudioScan.h"
#include "SongLibState.h"
#include "Header.h"
#include "MyMusic.h"
#include "PhotoScan.h"
#include "Renderer.h"
#include "SheetMusic.h"
#include "TextWriter.h"
#include "Textures.h"

#include <algorithm>
#include <sstream>

using namespace std;

// Without a text, it's what is known about MuseScore, or homr
struct HelpEntry {
  const char *name, *text;
};

struct HelpTopic {
  const char *name;
  vector<HelpEntry> entries;
};

static const vector<HelpTopic> &Topics() {
  static const vector<HelpTopic> topics = {
    { "Start", {
      { "Choose a song", "Open a folder in the library and click on a song. The time beside it is how long it lasts, and Sample plays its first few seconds." },
      { "Play at once", "Play, beside a song, skips the next steps. It uses your last devices, and the tracks you chose "
                        "for that song or, if it's new, for each hand the last time." },
      { "Choose devices", "At the top of the song's page: where sound goes (Output), what you play on (Input), and how many Keys "
                          "your piano has. Each is a button, and Off. Play sample and Test keys let you try them." },
#ifdef __ANDROID__
      { "Bluetooth", "At the end of Input: finds a piano with Bluetooth MIDI nearby, and chooses it. Turn on the piano's Bluetooth "
                     "first. Android asks to let the game find nearby devices, and before Android 12 Location has to be on. "
                     "Next time it's connected again by itself, if it's on." },
      { "Sound", "Built-in synth, the first output, plays the piano and other instruments on the speakers or headphones. "
                 "A piano with sounds of its own can be the output instead." },
      { "Away", "Locking the screen, closing the cover or going to another app pauses the song. It waits for you to go on." },
#elif defined(__APPLE__)
      { "Sound", "Built-in synth, an output, plays the piano and other instruments on the computer's speakers. "
                 "A piano with sounds of its own can be the output instead." },
#else
      { "Sound", "FluidSynth, an output, plays the piano and other instruments on the computer's speakers: make service, "
                 "in the folder of the source, sets it up. A piano with sounds of its own can be the output instead." },
#endif
      { "Voices", "A voice chosen on the piano's panel is heard for your notes on the output too. Some pianos also show "
                  "the instrument of each part on their own panel, the nearest of their voices, as the output plays it; "
                  "a piano with its own voices may need its MIDI receive channel set to ALL. "
                  "A keyboard without sound isn't an output: the output plays every key you press on it, "
                  "wrong ones too." },
      { "No piano?", "Without one, songs play automatically, and what you chose is kept for when it's connected. "
                     "Learn and You Play need a piano: the computer's keyboard, the mouse and touch are for Free Play." },
      { "Choose tracks", "Below them: who plays each track, or hand, by its icons, or All tracks at once. Then press Play Song. "
                         "A track's instrument is a button too. Of a song of yours in My Music, another one is kept in the song; "
                         "of the game's own, it's remembered and the file stays as it is. As in the song puts back what it had. "
                         "Various lists the instruments a track changes between." },
      { "Play", "Press each key when its note reaches the keyboard. Afterwards you see your grade, "
                "your timing and the wrong notes." },
      { "Bottom line", "While playing, shows how each hand or track is played, next to the color of its notes." },
      { "Hands", "Before your first note, and while paused, the keys of your next notes are marked in their colors, "
                 "with the key of the song and where each hand goes." },
      { "Small keyboard", "A controller known by its name (Launchkey 37, MPK249...) sets the size of the keys. "
                          "A song starts in the octave where most of your notes are; the others are played for you. "
                          ", and . move it, and the keys shown move along." },
      { "Piano keys", "While playing, hold the piano's lowest key and press the next white key to pause or go on, the second "
                      "to start again, the third to go back. These two keep the time played, but not the score. On the results, "
                      "the second plays it again and the third goes back." },
      { "Music from", "The songs of the game come from the Mutopia Project (www.mutopiaproject.org) and "
                      "G Major Music Theory (www.gmajormusictheory.org)." },
#ifdef __ANDROID__
      { "Sounds from", "The built-in synth's instruments are GeneralUser GS, by S. Christian Collins (www.schristiancollins.com)." },
#endif
    } },

    { "Tracks", {
      { "You Play", "You play this track, and the song doesn't wait for you." },
      { "Learning", "The song waits until you press the right keys. It needs a piano." },
      { "Automatic", "The game plays the track and shows its notes. Hidden tracks are heard, but not shown." },
      { "Linked", "The chain beside a hand's instrument. Linked, both hands play one instrument. Apart, each has its own, "
                  "and a voice chosen on the piano goes only to the hands you play or learn." },
      { "Silently", "You Play and Learning can leave out the sound of the notes you press." },
      { "At first", "Songs open with the tracks you last chose for them. A new song uses what you last chose for each hand. "
                    "If that leaves you nothing to play, the hands (or the only track) are Learning if there's a "
                    "piano, and automatic if not. Other tracks are automatic, and drums are hidden." },
      { "No piano", "Learn and You Play tracks are played automatically, just for that time. Midi Through doesn't count as one either." },
      { "One hand", "Set the hand to practice to Learning, and leave the other one automatic." },
      { "Split hands", "On a piano track with both hands, makes a track for each. The arrows move the lowest note of the "
                       "right hand, and Join undoes it. Kept for the song once you play it. A note beyond the split goes to the other hand." },
      { "Fix hands", "In your songs with a track for each hand, such as those read from recordings: pause, press Hands at the top, "
                     "and right click or double click a falling note to give it to the other hand. It's saved in the song right away, and "
                     "its practice stays with it. Undo all puts every note back where it was before the first change." },
      { "While playing", "The buttons at the bottom right change it at once: Learn, You Play or Auto, and which hand is yours. So do some keys: press ? to see them. "
                         "The score starts again, and what you played until then counts by itself. Auto isn't kept for the next time." },
      { "Retry", "When it's on for a track, a bar with missed notes is repeated." },
      { "All tracks", "The buttons at the top set every track at once." },
      { "Missed keys?", "Start the game with LINTHESIA_INPUT_LOG set to a file, or to nothing for the terminal. Each key you press "
                        "is written there, with the note it played or why it didn't count." } } },

    { "Sections", {
      { "What for", "Practice a hard part, or chunk, of a song by itself. Works whoever plays the tracks." },
      { "Select", "While playing, move the mouse and drag over the bar below the keyboard. Hold it, or double click (or tap) it, for a single "
                  "measure. A click or tap plays from there. The numbers on it are measures. F2 and F3 start or end the section at the current one." },
      { "Lead-in", "About two silent seconds come first, to get your hands ready. Page Up and Down stay in the section." },
      { "Repeat", "On, the section plays over and over. Off, it plays once and pauses, and Space plays it again. Also F4." },
      { "Start again", "Enter goes back to the start of the section." },
      { "Whole song", "Leaves the section, and the song goes on from there. Also F5, a right click on the bar, or Esc (if Remember isn't checked)." },
      { "Trim", "For songs of yours in My Music, such as a recording that caught the start of the next song: Trim, then Sure?, keeps "
                "only the section, and cuts the rest from the file. Undo trim, where Repeat is while paused, brings the whole song back. "
                "A trimmed song starts over in Progress." },
      { "Back", "Leaves the song but not the section, which is still there if you open the song again "
                "before another one. The house does the same, and so does Esc if Remember is checked." },
      { "Remember", "Checked, the song opens with this section next time. Only unchecking it forgets the section, "
                    "playing the whole song doesn't." },
      { "Score", "The first time through each note counts. Repeats are kept apart." } } },

    { "Free Play", {
      { "Start", "The first tile of the library. Play on your piano, or click or touch the keys on the screen. "
                 "The computer's keyboard works too if there's no other input." },
      { "Record", "Enter starts and ends it. With the metronome on, a bar is counted first. Otherwise it starts with your first note. "
                  "It records from the marker on, over what is there." },
      { "Pause", "Space pauses the recording, and resumes it at the same place, after a bar if the metronome is on. "
                 "While waiting for it to start, Space cancels it. Esc ends it, like Enter." },
      { "Play", "Space plays or pauses the tape, when not recording. Rewind goes to the start, Page Up and Down move 5 seconds, and a click on the tape goes there." },
      { "Part", "Drag over the tape to select a part. Play, Record and Erase then only use that part. Right click to deselect." },
      { "Split", "Drag the handle above the keys to where the hands meet, or use F2 and F3. The left hand is orange, and Save "
                 "makes a track for each. The button at the top turns it off, without forgetting the hands." },
      { "Shifting split", "While recording, moving it counts from then on. Otherwise it changes the selected part, or the whole tape "
                          "if there's none. It follows the tape, also when a part is recorded again." },
      { "Crossed hands", "Right click or double click (or tap) a falling note, when not recording, to give it to the other hand. "
                         "Moving the split there later sorts its notes again." },
      { "Erase", "Erase rest ends the tape at the marker, Erase part leaves silence, and Clear tape removes everything. "
                 "Undo takes back each of these, recordings, and changes of hands." },
      { "Save", "Asks for a name, and adds a MIDI file to My Music, in Recordings. Practice, in its place, then opens it "
                "like any song, with sections to repeat. The tape stays until you close the game." },
      { "Sheet music", "Writes the tape as a PDF in My Music, Sheet Music, and opens it. Record to the "
                       "metronome for the right rhythm. The tape isn't changed. See Sheet." },
      { "Metronome", "Ctrl+M, or holding the piano's lowest key and then pressing the 4th white key above it, turns it on and off. "
                     "Left and Right change its tempo, and the button beside it the beats of a bar. It keeps the beat in the background." },
      { "Speed", "At the bottom right. How fast the tape plays. It doesn't change the recording." },
      { "Sound", "The button left of the volume (beside Back, on a small screen) chooses the instrument, of both hands, "
                 "or of each alone while the split is on. Save keeps them in the recording. A voice chosen on the piano is the right hand's." },
      { "Keys", "In Sound, the size of your piano, as with the devices. A smaller one follows the octave you play in: "
                "< and >, or Octave there." },
      { "Ensemble", "In a session of the network, others in Free Play see and hear you, if they chose to (the network button), "
                    "and you them. When the host opens Free Play the others come too, and keep its metronome. "
                    "A song the host opens then opens for all." } } },

    { "Together", {
      { "Network", "The button at the top right. Turn it On on each device: it then tells others the device's name. "
                   "Grey is off, blue on, green connected, and it flashes while someone takes a break or the song is paused. "
                   "Ctrl+N opens it, turned on; again, it closes and turns off if nobody is connected. It also turns off "
                   "after 30 minutes with nobody." },
      { "Join", "One device hosts, and the others press Join beside it in the list. The host chooses the song." },
      { "By address", "Under Advanced: a host that isn't listed, over a VPN such as Tailscale. This and Join aren't encrypted: "
                      "use them only on networks you trust." },
#ifdef HAVE_DATACHANNEL
      { "Invite", "Over the internet: the host presses Create invite and sends the copied code. The guest copies it, presses "
                  "Paste invite, and sends the reply back, which the host copies and presses Paste reply. It's encrypted, "
                  "and holds your network addresses." },
      { "Code name", "Up to 4 letters or digits that your codes start with, LIN unless you type another." },
#endif
      { "Quiet", "A banner tells when somebody isn't heard from, and counts down before giving up: 10 seconds when joined "
                 "from the list or by address, 25 by invite, 60 when the other device switched to another app, 5 minutes on a break. "
                 "A lost invite needs a new one: the others come back by themselves." },
      { "Break", "Taking a break, in the Network panel, tells the others, who then wait up to 5 minutes through silence. "
                 "It doesn't pause the song." },
      { "One bar late", "In Free Play, hears the others a bar later, so a slow connection doesn't pull the beat apart." },
      { "Hear and see", "In a song together each part is played once: by the host's device, so the others, nearby, hear it from there. "
                        "On another device, turn on Hear in the Network panel to play the parts there too; See lights the keys the others press, in their colors. "
                        "Over a VPN or an invite, where the host's device isn't nearby, Hear comes on by itself." },
      { "Who leads", "Playing together, a tag in the top corner shows whether this device hosts or follows, and whom it follows." } } },

    { "Library", {
      { "Drills", "Scales, arpeggios, chords, progressions and five finger exercises, in every key. Jazz has blues, bebop and pentatonic "
                  "scales and modes, swung, and rootless voicings over a walking bass: ii V I (also with a tritone sub or altered), "
                  "turnarounds, rhythm changes, and a jazz and a minor blues." },
      { "Learning", "Songs sorted from first steps to harder ones. Jazz has blues, a rag and a slow blues ballad, of all levels." },
      { "Graded", "Well-known tunes, arranged for each level from first steps to medium. They grow from one hand alone to both hands with chords." },
      { "Holiday, Popular", "Christmas songs, and tunes that were popular long ago, of several levels. Search can find those of one level." },
      { "My Music", "Add music, its first tile, opens a window to choose files. Or drop files or folders onto the game. With MuseScore 4 "
                   "also scores: MusicXML (musicxml, mxl, xml) and its own (mscz, mscx). They become songs, with a track for each staff. And photos of sheet music: see Photos. "
                   "Record audio and Add from a link make recordings, which become songs: see Audio." },
      { "Search", "Beside Free Play, at the bottom, or Ctrl+F: type words of a song's name or of its folders, in any order, to find it in the whole library and My Music. "
                  "The buttons above the songs find only those that are as hard, with or without words; All, or the same one again, finds every song. The button after them leaves out songs shorter than 40 seconds, such as drills, or than a few minutes. "
                  "Down chooses among the songs, and Enter opens one. Back, or Escape, leaves it. A song you open from it leads back to it." },
      { "Playlists", "Add, below Play in Search, puts a song in a playlist, or a new one. Playlists, at the bottom and beside Search, has them, for every profile. "
                     "Play, on a playlist, plays its songs one after the other, and on one of its songs, that and those after it. After each song, Back goes on to the next, and Home leaves the playlist. The share button, with the Network on, sends the playlist to one device, to everyone, or to an address such as a VPN's; they're asked before they keep it. Remove takes a song out, Delete the playlist, but not its songs. Export copies its songs into Music, Linthesia Playlists, in order, with an .m3u file." },
      { "Again", "A song of My Music dropped onto the game again is asked about: a simpler or fuller version of it, its recording read as a piano, "
                 "or matched to a recording: see Match in Audio." },
      { "Uploads", "In My Music: what was added and when, how it went, and what to check. Open goes to the song, and Folder to "
                   "where it is. It's kept, and goes on while you play. Clear list forgets it, but not the songs." },
      { "Rename", "Below Play, in My Music, for your songs and folders. The score of a song, its sections, progress and place "
                  "in Uploads stay with it. Sheet music PDFs keep the old name." },
      { "Simpler", "Below Sample, beside hard songs: adds a simpler version beside it, with the melody in the right hand and a bass note "
                   "on the beats in the left. Songs of the game get theirs in My Music." },
      { "Fuller", "In its place, beside other songs: adds a fuller version, with all of it and notes of its chords under the melody and above the bass. "
                  "If that isn't enough to be a level harder, long bass notes become eighths. A melody alone gets a bass." },
      { "Learn", "After opening a song: its hardest bars, and the parts that come back, to be practiced again and again. Back leads there again. "
                 "Only what stands out, so not every song has them." },
      { "Delete", "In Uploads. The song, its score and its sheet music go to the trash. Its practice, section and tracks are forgotten for good, unless "
                  "another song has the same notes. You see what it is first. The recording or photo that you added stays where it is, but the copy of a recording "
                  "kept beside its songs goes too, with the last of them." },
      { "How hard", "Below each song, from First steps to Harder as in Learning, then Very hard and Expert. It's estimated from the notes "
                    "of both hands, with what makes it so: wide chords (over a ninth), too many keys (over five), leaps, speed." },
      { "Your drills", "Songs in a folder called Drills count as drills. A folder inside of it names their type." },
      { "Sheet music", "The page beside a song's Sample makes a PDF of it. See Sheet. "
                       "Songs that were played freely may have the wrong rhythm or key." },
      { "On the disk", "The arrow on a folder shows it in the file manager of the desktop." },
      { "Moving around", "Back leads to the folder above, and the house at the bottom left, the logo or the Home key to the top." } } },

    { "Sheet", {
      { "MuseScore", "" },
      { "Optional", "Sheet music is written by MuseScore 4, a free program of its own. The rest of the game doesn't need it. "
                    "The game's own songs come with their sheet music, for the tracks they start with. For other songs and tracks "
                    "it's needed, and without it their buttons for sheet music are hidden or greyed." },
      { "Install it", "On Ubuntu: make sheet-music, in the folder of the source, or: sudo snap install musescore. Or from musescore.org. Opening this page looks for it again." },
      { "Not with apt", "Ubuntu's own packages are versions 2 and 3, which are too old." },
      { "AppImage", "Start the game with LINTHESIA_MUSESCORE set to the whole path of the file, which has to be executable." },
      { "Instruments", "Only the piano is written, and no track that's hidden or not played. The last button of the Sheet row, when choosing "
                       "tracks, is for all instruments. A song without a piano has them anyway." },
      { "While playing", "F7, or Sheet at the top, shows it above the falling notes, then instead of them, then alone, without the keys too, "
                         "then not at all. The button says which. On the song's screen, the Sheet row chooses it. Each song "
                         "keeps its own, and one never played has the last that was chosen. "
                         "The measure being played is marked. The song has to keep the beat." },
      { "Paused", "Scroll the sheet with the wheel, by dragging it up or down, or with Up and Down. Click on a measure to go there: "
                  "its first keys light up, and what is skipped doesn't count as missed." },
      { "Select", "Paused, drag along the measures to practice only those: a section, like on the progress bar, "
                  "but exact in any meter. Right click, F5 or Whole song ends it." },
      { "PDF files", "The page beside a song in the library, and Sheet music in Free Play, make them in My Music, Sheet Music." } } },

    { "Photos", {
      { "homr", "" },
      { "Optional", "Photos and scans of printed sheet music are read by homr, a free program of its own, and become songs with "
                    "MuseScore 4. The rest of the game needs neither. Everything stays on this computer." },
      { "Install it", "In the folder of the source: make photos (about 700 MB, with MuseScore if it's missing). "
                      "Add music, in My Music, has the command and a button to copy it. Without the source, in this order:" },
      { "1. uv", "sudo snap install astral-uv --classic" },
      { "2. homr", "uv tool install --python 3.12 'homr[cpu] @ git+https://github.com/liebharc/homr@" HOMR_COMMIT "'" },
      { "3. Its models", "~/.local/bin/homr --init" },
      { "Use it", "Drop photos (jpg or png), or a folder with only photos, onto the window. Each takes half a minute or more, "
                  "one after the other, with 2 GB of memory. You can play meanwhile, and see how it goes in Uploads. Closing the game stops it." },
      { "Several pages", "Photos called name-1, name-2 and so on, added together, become one song. So do two pages side by side in one photo." },
      { "Kept", "A copy of the photos is kept beside the song in My Music, and renamed and deleted with it. Drop it again to read it again." },
      { "Good photos", "All of the page, flat and sharp, filling the picture, upright, at least 800 pixels wide. "
                       "Pencil is fine beside the notes, but not on them." },
      { "Check", "Nothing is read perfectly. When it's done you're told which bars have the wrong length, or an octave mark "
                 "that may not be there. Uploads keeps it. Wrong notes aren't noticed." },
      { "Correct", "Beside each song in My Music is its score (musicxml). Open it in MuseScore, correct and save it, "
                   "and drop it onto the window. It's added as another song." },
      { "Other place", "Start the game with LINTHESIA_HOMR set to the whole path of homr, or to nothing to never use it." } } },

    { "Audio", {
      { "linthesia-audio", "" },
      { "Optional", "Recordings are read by free models, Transkun or AMT-APC (the notes) and beat_this (the beats), and become "
                    "songs. Nothing else needs it. Everything stays on this computer." },
      { "Install it", "In the folder of the source: make audio (about 1.2 GB). MuseScore isn't needed." },
      { "Use it", "Drop recordings (mp3, wav, flac or ogg, up to 20 minutes) onto the window, by themselves and not in a folder. Each takes "
                  "one to four times as long as it plays, and 1.5 GB of memory. You can play meanwhile. Closing the game stops it." },
      { "Uploads", "In My Music, shows how far it is, and has a button to cancel it. Afterwards, Sample plays the first 30 seconds." },
      { "A song", "With any instruments or voices, choose the piano cover when you're asked. It's arranged for the piano by another model, AMT-APC, "
                  "which isn't for commercial use. It takes two to four times as long as the song." },
      { "Only a piano", "Recorded clearly. It's written as it was played. Of a band, many notes would be missing or wrong." },
      { "Simpler", "Cover and simpler one also makes a version with only the melody in the right hand and a bass note on the beats in the left. "
                   "Any song can get one later: Simpler, below hard songs, or drop the song from My Music onto the window again." },
      { "Kept", "The recording stays beside its songs in My Music, by their name, so it can be read again: drop a piano cover onto the window, "
                "and choose Read as a piano. Removing the last song of it removes the recording too." },
      { "Match", "A song from sheet music or a photo, as someone plays it: Match, below your songs in My Music (or drop one onto the window again "
                 "and choose Match a recording). Then drop a recording of it, choose one, record it or give a link. Its notes, hands and bars stay. The timing and how loud each note "
                 "is come from the recording, and notes a semitone or an octave from what's heard are corrected. It's added beside it, as played." },
      { "Record", "Record audio, in My Music: what the computer plays (such as a song in a web browser), or a microphone. It uses pw-record, "
                  "or parecord, ffmpeg or arecord when that can't, whichever is there. Take your time to start the song: it stops by itself 8 seconds "
                  "after it ends, or when you stop it, and the silence before and after it is cut. Then it's read like a dropped recording." },
      { "Links", "Add from a link, in My Music: the link of a page with a song (Ctrl+V pastes it). Its sound is taken with yt-dlp and ffmpeg, "
                 "and then read like a dropped recording. Install them in the folder of the source: make links. Only take what you may download." },
      { "Hands", "Each gets a track. They're guessed from the notes and the keys held down, and a broken chord under a melody is the left hand's, "
                 "also where it begins alone. Some are still in the wrong hand, mostly where the hands meet or cross." },
      { "Short notes", "Very short notes much quieter than those around them, which a string ringing along makes, are left out. "
                       "Quick notes of a fast melody or a flourish stay." },
      { "Beats", "The bars and the sheet music follow the beats that were heard. If they were played freely, these may be wrong, "
                 "though the notes fall as they were played. Uploads tells if something seems wrong." },
      { "Other place", "Start the game with LINTHESIA_AUDIO set to the whole path of linthesia-audio, or to nothing to never use it." } } },

    { "Progress", {
      { "Profiles", "The button with your name, at the top right. Each profile has its own progress, "
                    "colors, font, size and volume." },
      { "Overview", "Progress, at the bottom of the library: how long you have practiced, how accurately, and how many days in a row." },
      { "Sessions", "A session starts when you play, and ends with a break of 30 minutes. "
                    "Click on one to see what songs and drills were done." },
      { "Songs, drills", "Your tries, best result and practice time for each. Sample plays its start, Open shows its page, and Play plays it again at once. "
                         "One is learned once it's completed with 90 % good notes." },
      { "Score", "While playing, the points of both hands together, and of each if you play both as tracks of their own." },
      { "Streaks", "Playing 5 notes or chords in a row without a mistake starts fireworks, then 7 more, 9 more and so on. "
                   "Beating your best in the song makes them bigger. In Learning, 3 seconds of waiting end a streak." },
      { "Practice time", "Leaves out pauses, and anything after a minute without pressing a key." } } },

    { "Looks", {
      { "Theme, color", "The Theme button at the top right has dark, light, and auto to be like the desktop. "
                        "Drag on the rainbow for any color." },
      { "Lightness", "Also there: pick a shade from black to white, or drag the slider. Dark and light each keep their own." },
      { "Font, size", "Also there. The button with the name of the font opens the list of fonts. The size is at its top right." },
      { "Notes, on time", "Also with the theme: falling notes of ice, rock or lava, and what a note hit right on time bursts into, also at the end of a song played in time, and from keys you press in Free Play." },
      { "Your picture", "Choose Change picture where you choose who is playing." },
      { "Background", "Behind the falling notes, chosen there too: a color, a pattern or a picture of yours, dimmed as you like." },
      { "Full screen", "Press F11, or the button with four corners." },
      { "Volume", "Drag the slider when choosing tracks, or while playing." } } },

    { "Keys", {
      { "Space", "Pause, while playing. In Free Play, pause or resume the recording, or play the tape." },
      { "Shift+Space", "While playing, starts the section again or, without one, the song. That's a new attempt." },
      { "Left, Right", "Slower or faster, while playing. In Free Play, the metronome. In Help and Progress, the tabs. In lists, they turn the page, "
                         "or once a song or folder is chosen with Up or Down, go to the one beside it." },
      { "Up, Down", "Zoom, also beside the octave while playing: show less or more of the song at once. Paused, they scroll the sheet music if it's shown. A click on Zoom puts it back as it was. "
                      "In the song library, they choose a song or folder, and Enter opens it. In Uploads and Progress, a row: then Tab "
                      "chooses its button, and Enter presses it." },
      { "Page Up, Down", "Go back or forward 5 seconds. In the song library and Progress, turn the page." },
      { "F2, F3", "Start or end a section at the bar being played. In Free Play, move the split a key down or up." },
      { "F4, F5", "Repeat the section or play it once, and go back to the whole song." },
      { "R", "The whole song as a section, repeated, as if you dragged over all of its bars. With a section, repeat it or "
             "play it once. Not while the computer's keyboard plays notes, where R is one." },
      { "F7", "Show the sheet music above the falling notes, instead of them, alone without the keys, or not at all." },
      { "F10", "Less, at the bottom right, keeps only one row of controls below the keys, for more falling notes. More brings back the rest." },
      { "? or F1", "Shows these keys while playing, and pauses the song. So does Keys, at the bottom left. In the song library, "
                     "this tab of Help." },
      { "L, K, A", "Learn, You Play or Auto, while playing. F8 goes through them." },
      { "Z, X, C", "The left hand, both or the right one is yours, while playing. F9 goes through them." },
      { "M", "Remember the section, or not." },
      { "Enter", "Start the section again. In Free Play, start or end recording. In the song library, open the song or folder that's chosen. "
                 "In Uploads and Progress, press the button chosen with Up, Down and Tab." },
      { ", and .", "Move what you play an octave down or up. A click on Octave, while playing, puts it back." },
      { "- and +", "Quieter or louder. If you play on the computer's keyboard they're notes, so use Ctrl or the keypad." },
      { "Esc", "Back. First a section not remembered goes, and in Free Play it stops. Only Exit leaves the game." },
      { "Home", "Song library." },
      { "F11", "Full screen." },
      { "Ctrl+F, P, R", "In the song library: Search, Progress, and the song that was opened last." },
      { "Tab, Shift+Tab", "In Search: the next or the previous of how hard the songs are." },
      { "Ctrl+N", "In the song library, a song's screen and Free Play: the network's panel, turned on. Again: closed, "
                  "and off if nobody is connected." },
      { "Ctrl+M", "In Free Play: the metronome on or off. On the piano, hold its lowest key, then press the 4th white "
                  "key above it." },
      { "Ctrl+T", "Theme: dark, light, or like the desktop, in turn. From anywhere." },
      { "Ctrl+Q", "Quit, from anywhere. A song being played is saved, as when the window is closed." } } }
  };
  return topics;
}

static vector<string> Wrap(const string &text, int size, int width) {
  vector<string> lines(1);
  istringstream in(text);
  for (string word; in >> word;) {
    const string longer = lines.back().empty() ? word : lines.back() + " " + word;
    if (lines.back().empty() || TextWriter::Width(longer, size) <= width)
      lines.back() = longer;
    else
      lines.push_back(word);
  }
  return lines;
}

HelpState::HelpState(const SharedState &state, const string &topic) : m_state(state) {
  for (size_t i = 0; i < Topics().size(); ++i)
    if (Topics()[i].name == topic)
      m_topic = static_cast<int>(i);
}

void HelpState::Init() {
  m_tabs.resize(Topics().size());

  // It may have been installed after reading how to
  SheetMusic::SearchAgain();
  Resize();
}

void HelpState::Resize() {
  // As wide as fits, up to a size
  const int Gap = 8;
  const int count = static_cast<int>(m_tabs.size());
  const int width = min(120, (GetStateWidth() - 2 * Layout::ScreenMarginX + Gap) / count - Gap);
  for (int i = 0; i < count; ++i)
    m_tabs[i] = ButtonState(Layout::ScreenMarginX + i * (width + Gap), Layout::ScreenMarginY + 10, width, 34);

  m_back = Layout::BottomLeft(0, GetStateHeight());
  m_more = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_earlier = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
}

void HelpState::Update() {
  const MouseInfo mouse = Mouse();

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  m_back.Update(mouse);

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  // The library imports what's dropped
  if (MyMusic::HasDrops() || IsKeyPressed(KeyEscape) || m_back.hit) {
    ChangeState(new SongLibState(m_state));
    return;
  }

  const int last = static_cast<int>(m_tabs.size()) - 1, topic = m_topic;
  if (IsKeyPressed(KeyLeft)) m_topic = max(0, m_topic - 1);
  if (IsKeyPressed(KeyRight)) m_topic = min(last, m_topic + 1);

  for (int i = 0; i <= last; ++i) {
    m_tabs[i].Update(mouse);
    if (m_tabs[i].hit)
      m_topic = i;
  }
  if (m_topic != topic)
    m_first = 0;

  // A long topic scrolls, an entry at a time
  const Arranged arranged = Arrange();
  m_earlier.Update(mouse);
  m_more.Update(mouse);
  int steps = -mouse.wheel;
  if (IsKeyPressed(KeyUp) || (m_first > 0 && m_earlier.hit)) --steps;
  if (IsKeyPressed(KeyDown) || (m_first < arranged.last_first && m_more.hit)) ++steps;
  m_first = static_cast<size_t>(max(0, min(static_cast<int>(arranged.last_first), static_cast<int>(m_first) + steps)));
}

int HelpState::TextTop() const {
  return Layout::ScreenMarginY + 64;
}

HelpState::Arranged HelpState::Arrange() const {
  // Smaller than that is hard to read: it scrolls instead
  const int SmallestSize = 11;
  const vector<HelpEntry> &entries = Topics()[m_topic].entries;
  const int available = GetStateHeight() - Layout::ScreenMarginY - 8 - TextTop();
  const int left = Layout::ScreenMarginX + 12;

  Arranged a;
  vector<int> heights;
  for (a.size = 18;; --a.size) {
    a.line = a.size * 3 / 2;
    a.gap = a.size;
    a.text_x = left + a.size * 9;

    int height = 0;
    a.texts.clear();
    heights.clear();
    for (size_t i = 0; i < entries.size(); ++i) {
      const string text = *entries[i].text ? entries[i].text :
                          string(entries[i].name) == "homr" ? PhotoScan::Status() :
                          string(entries[i].name) == "linthesia-audio" ? AudioScan::Status() : SheetMusic::Status();
      a.texts.push_back(Wrap(text, a.size, GetStateWidth() - left - a.text_x));
      heights.push_back(static_cast<int>(a.texts.back().size()) * a.line + a.gap);
      height += heights.back();
    }
    if (height - a.gap <= available || a.size <= SmallestSize)
      break;
  }

  // How many fit from the first one shown, and from the end back
  const size_t first = min(m_first, entries.size());
  int used = 0;
  for (size_t i = first; i < entries.size() && used + heights[i] - a.gap <= available; ++i, ++a.shown)
    used += heights[i];
  a.shown = max<size_t>(a.shown, min<size_t>(1, entries.size() - first));
  used = 0;
  a.last_first = entries.size();
  while (a.last_first > 0 && used + heights[a.last_first - 1] - a.gap <= available)
    used += heights[--a.last_first];
  a.last_first = min(a.last_first, entries.empty() ? 0 : entries.size() - 1);
  return a;
}

void HelpState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawTitle(renderer, "Help");
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);
  Layout::DrawVersion(renderer, GetStateWidth(), GetStateHeight());

  for (size_t i = 0; i < m_tabs.size(); ++i)
    Layout::DrawTextButton(renderer, m_tabs[i], Topics()[i].name, static_cast<int>(i) == m_topic);
  Layout::DrawIconButton(renderer, m_back, Layout::IconBack, "Back");

  const vector<HelpEntry> &entries = Topics()[m_topic].entries;
  const Arranged a = Arrange();
  const int left = Layout::ScreenMarginX + 12;

  int y = TextTop();
  for (size_t i = m_first; i < m_first + a.shown && i < entries.size(); ++i) {
    TextWriter name(left, y, renderer, false, a.size);
    name << Text(entries[i].name, Gray);

    for (size_t j = 0; j < a.texts[i].size(); ++j) {
      TextWriter text(a.text_x, y, renderer, false, a.size);
      text << a.texts[i][j];
      y += a.line;
    }
    y += a.gap;
  }

  // Scrolled with the wheel, Up and Down, or these
  if (a.last_first > 0) {
    Layout::DrawTextButton(renderer, m_earlier, "Earlier", false, m_first > 0);
    Layout::DrawTextButton(renderer, m_more, "More", false, m_first < a.last_first);
  }
}
