#pragma once

#include <string>
#include <vector>

namespace Mdk::VitaApp
{
    // The bubble, the start page and the opening picture from the player's own copy of the game: this
    // app comes with plain ones. The last frame of the menu's movie (MISC/FLIC/MDK12.FLC), cut to size, goes
    // over the Vita's copies of the pictures; it shows them after a restart.
    //   MDK12.FLC ─► last frame ─┬─► icon0.png  128 x 128
    //                           ├─► pic0.png   960 x 544      ─► ur0:appmeta/<title id>
    //                           └─► bg0.png    840 x 500
    // Reaching ur0:appmeta takes HENkaku's "Enable Unsafe Homebrew"; without it nothing is offered.
    class Artwork
    {
    public:
        // notes: the file that remembers the player's answer and the bubble that was on after it.
        Artwork(std::string game, std::string notes);

        // The player hasn't been asked yet, and the bubble's folder can be written to.
        bool Wanted() const;

        // An update put the plain bubble back on after the setup was done: the pictures are to be made
        // again, unasked.
        bool Outdated() const;

        // This installation hasn't restarted the Vita for its pictures yet. Once each: were they never to
        // look settled, the Vita would restart at every start.
        bool MayRestart() const;

        // Makes the pictures and puts them there; false when a file can't be read or written.
        bool Install() const;

        // Remembers the answer (made, or the plain one kept) for good.
        void Settle(bool made) const;

        // The three pictures, as PNGs of 8 bits (the Vita takes no others): icon0, pic0, bg0.
        std::vector<std::vector<unsigned char>> Make() const;

    private:
        std::string _game, _notes;
    };
}
