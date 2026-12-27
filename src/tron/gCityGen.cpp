/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.

***************************************************************************

*/

#include "gCityGen.h"
#include "gSeedRandom.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace
{
    using namespace gCityGen;

    int const s_floorHeight = 3;            // of decks, the same as in procedural arenas
    int const s_dx[4] = { 0, 1, 0, -1 };    // north, east, south, west
    int const s_dy[4] = { 1, 0, -1, 0 };

    int Opposite( int side ) { return ( side + 2 ) % 4; }

    // what a piece offers its neighbour on one side
    enum Socket
    {
        Solid,      // wall of a building
        Closed,     // long side of a street
        Exit,       // a street leaves here
        Open,       // open ground
        Foot,       // bottom of a ramp from the ground
        Flank,      // long side of a ramp
        Floor1,     // a deck goes on here
        Floor2
    };

    bool Fits( Socket a, Socket b )
    {
        if ( a > b )
        {
            std::swap( a, b );
        }
        switch ( a )
        {
        case Solid:  return b != Exit && b != Foot && b != Floor1 && b != Floor2;
        case Closed: return false;          // between streets, there is always a building
        case Exit:   return b == Exit || b == Open || b == Foot;
        case Open:   return b == Open || b == Foot || b == Flank;
        case Foot:   return b == Foot;
        case Flank:  return b == Flank;
        default:     return a == b;
        }
    }

    enum Shape { Straight, Corner, Tee, Cross, ShapeCount };

    struct Piece
    {
        Cell cell;
        Socket sockets[4];
        Shape shape = Straight; // of streets
        int joints = 0;         // of decks: sides where they go on
    };

    // how often a piece comes up, by terrain; streets by shape, decks and ramps by floor
    struct Weights
    {
        int size;           // cells per side of the zone
        int building, square;
        int street[ ShapeCount ];
        int deck[2], bridge, ramp[2];
        int low, high;      // height of the buildings
    };

    Weights const s_weights[ TerrainCount ] =
    {
        // size  bld  squ   straight corner tee cross   decks       bridge ramps       heights
        {   15,  500,   4, {  60,    260,   160,  20 }, {   0,   0 },    0, {   0,   0 }, 8, 20 },
        {   11,   60,  30, {  60,     60,    60,  60 }, { 130, 110 },   60, { 260, 220 }, 14, 28 },
        {   11,  260,  60, {  60,     40,    60,  60 }, {  90,   0 },  520, { 160,   0 }, 12, 26 },
        {   11,  420,   2, { 700,      4,    50,  90 }, {   0,   0 },    0, {   0,   0 }, 18, 42 },
        {   13,  420,   6, { 160,     80,    80,  20 }, {   0,   0 },    0, {   0,   0 }, 8, 18 },
    };

    std::vector< Piece > MakePieces()
    {
        std::vector< Piece > pieces;
        Piece building;
        building.cell.kind = Building;
        std::fill( building.sockets, building.sockets + 4, Solid );
        pieces.push_back( building );

        Piece square;
        std::fill( square.sockets, square.sockets + 4, Open );
        pieces.push_back( square );

        for ( int sides = 1; sides < 16; ++sides )
        {
            int count = 0;
            for ( int d = 0; d < 4; ++d )
            {
                count += sides >> d & 1;
            }
            // no dead ends
            if ( count >= 2 )
            {
                Piece street;
                street.cell.kind = Street;
                street.shape = count == 4 ? Cross : count == 3 ? Tee : sides == 5 || sides == 10 ? Straight : Corner;
                for ( int d = 0; d < 4; ++d )
                {
                    street.sockets[d] = sides >> d & 1 ? Exit : Closed;
                }
                pieces.push_back( street );
            }
            for ( int floor = 1; floor <= 2; ++floor )
            {
                Piece deck;
                deck.cell.kind = Deck;
                deck.cell.floor = floor;
                deck.joints = count;
                for ( int d = 0; d < 4; ++d )
                {
                    deck.sockets[d] = sides >> d & 1 ? ( floor == 1 ? Floor1 : Floor2 ) : Open;
                }
                pieces.push_back( deck );
            }
        }
        for ( int d = 0; d < 4; ++d )
        {
            if ( d < 2 )
            {
                Piece bridge;
                bridge.cell.kind = Bridge;
                bridge.cell.side = d;
                bridge.cell.floor = 1;
                std::fill( bridge.sockets, bridge.sockets + 4, Open );
                bridge.sockets[d] = bridge.sockets[ Opposite( d ) ] = Floor1;
                pieces.push_back( bridge );
            }
            for ( int floor = 1; floor <= 2; ++floor )
            {
                Piece ramp;
                ramp.cell.kind = Ramp;
                ramp.cell.side = d;
                ramp.cell.floor = floor;
                std::fill( ramp.sockets, ramp.sockets + 4, Flank );
                ramp.sockets[d] = floor == 1 ? Floor1 : Floor2;
                ramp.sockets[ Opposite( d ) ] = floor == 1 ? Foot : Floor1;
                pieces.push_back( ramp );
            }
        }
        return pieces;
    }

    int Weight( Piece const & piece, Weights const & w )
    {
        switch ( piece.cell.kind )
        {
        case Building: return w.building;
        case Square:   return w.square;
        case Street:   return w.street[ piece.shape ] / ( piece.shape == Straight ? 2 : piece.shape == Cross ? 1 : 4 );
        case Deck:     return w.deck[ piece.cell.floor - 1 ] / ( piece.joints == 1 ? 8 : 4 );
        case Bridge:   return w.bridge / 2;
        case Ramp:     return w.ramp[ piece.cell.floor - 1 ] / 4;
        }
        return 0;
    }

    // what the plan of the streets wants in a cell
    enum Use
    {
        Block,      // buildings
        Way,        // anything one can drive on
        Ground      // open ground
    };

    typedef std::uint64_t Set; // of pieces

    class Collapse
    {
    public:
        Collapse( std::vector< Piece > const & pieces, Terrain terrain, gSeedRandom & random )
        : pieces_( pieces ), random_( random ), size_( s_weights[ terrain ].size )
        {
            int const count = pieces_.size();
            for ( int i = 0; i < count; ++i )
            {
                weights_.push_back( Weight( pieces_[i], s_weights[ terrain ] ) );
            }
            for ( int d = 0; d < 4; ++d )
            {
                fits_[d].assign( count, 0 );
                for ( int i = 0; i < count; ++i )
                {
                    for ( int j = 0; j < count; ++j )
                    {
                        if ( Fits( pieces_[i].sockets[d], pieces_[j].sockets[ Opposite( d ) ] ) )
                        {
                            fits_[d][i] |= Set( 1 ) << j;
                        }
                    }
                }
            }
            // the same piece after half a turn
            for ( int i = 0; i < count; ++i )
            {
                for ( int j = 0; j < count; ++j )
                {
                    Piece const & a = pieces_[i], & b = pieces_[j];
                    bool same = a.cell.kind == b.cell.kind && a.cell.floor == b.cell.floor;
                    for ( int d = 0; d < 4; ++d )
                    {
                        same = same && a.sockets[d] == b.sockets[ Opposite( d ) ];
                    }
                    if ( same )
                    {
                        turned_.push_back( j );
                        break;
                    }
                }
            }
        }

        //! puts a piece everywhere; false if it got stuck. plan: what each cell has to be
        bool Run( std::vector< Use > const & plan, std::vector< int > & result )
        {
            Set all = 0;
            for ( size_t i = 0; i < pieces_.size(); ++i )
            {
                if ( weights_[i] > 0 )
                {
                    all |= Set( 1 ) << i;
                }
            }
            sets_.assign( size_ * size_, all );
            queue_.clear();
            int const middle = size_ * size_ / 2;
            for ( size_t i = 0; i < pieces_.size(); ++i )
            {
                if ( turned_[i] != static_cast< int >( i ) )
                {
                    sets_[ middle ] &= ~( Set( 1 ) << i );
                }
            }
            for ( int c = 0; c < size_ * size_; ++c )
            {
                // (the first piece is the building, the second one the square)
                sets_[c] = plan[c] == Block ? Set( 1 ) : plan[c] == Ground ? Set( 1 ) << 1 : sets_[c] & ~Set( 1 );
                if ( !sets_[c] )
                {
                    return false;
                }
                queue_.push_back( c );
            }
            if ( !Propagate() )
            {
                return false;
            }

            for ( ;; )
            {
                // the cell with the fewest choices left
                int best = -1, bestCount = 1000000;
                for ( int c = 0; c < size_ * size_; ++c )
                {
                    int count = 0;
                    for ( Set s = sets_[c]; s; s &= s - 1 )
                    {
                        ++count;
                    }
                    count = count * 16 + random_.Range( 0, 15 );
                    if ( count >= 32 && count < bestCount )
                    {
                        best = c;
                        bestCount = count;
                    }
                }
                if ( best < 0 )
                {
                    break;
                }

                int total = 0;
                for ( size_t i = 0; i < pieces_.size(); ++i )
                {
                    total += sets_[ best ] >> i & 1 ? weights_[i] : 0;
                }
                int pick = random_.Range( 0, total - 1 ), piece = 0;
                for ( size_t i = 0; i < pieces_.size(); ++i )
                {
                    if ( sets_[ best ] >> i & 1 )
                    {
                        piece = i;
                        pick -= weights_[i];
                        if ( pick < 0 )
                        {
                            break;
                        }
                    }
                }
                int const other = size_ * size_ - 1 - best;
                sets_[ best ] = Set( 1 ) << piece;
                queue_.push_back( best );
                if ( other != best )
                {
                    sets_[ other ] &= Set( 1 ) << turned_[ piece ];
                    if ( !sets_[ other ] )
                    {
                        return false;
                    }
                    queue_.push_back( other );
                }
                if ( !Propagate() )
                {
                    return false;
                }
            }

            result.assign( size_ * size_, 0 );
            for ( int c = 0; c < size_ * size_; ++c )
            {
                while ( !( sets_[c] >> result[c] & 1 ) )
                {
                    ++result[c];
                }
            }
            return true;
        }

    private:
        bool Propagate()
        {
            while ( !queue_.empty() )
            {
                int const c = queue_.back(), x = c % size_, y = c / size_;
                queue_.pop_back();
                for ( int d = 0; d < 4; ++d )
                {
                    int const nx = x + s_dx[d], ny = y + s_dy[d];
                    if ( nx < 0 || ny < 0 || nx >= size_ || ny >= size_ )
                    {
                        continue;
                    }
                    Set allowed = 0;
                    for ( size_t i = 0; i < pieces_.size(); ++i )
                    {
                        if ( sets_[c] >> i & 1 )
                        {
                            allowed |= fits_[d][i];
                        }
                    }
                    Set & neighbour = sets_[ ny * size_ + nx ];
                    if ( neighbour & ~allowed )
                    {
                        neighbour &= allowed;
                        if ( !neighbour )
                        {
                            return false;
                        }
                        queue_.push_back( ny * size_ + nx );
                    }
                }
            }
            return true;
        }

        std::vector< Piece > const & pieces_;
        gSeedRandom & random_;
        int size_;
        std::vector< int > weights_, turned_;
        std::vector< Set > fits_[4];
        std::vector< Set > sets_;
        std::vector< int > queue_;
    };

    // the big square, for the plaza: in cells from the middle
    bool InPlaza( int x, int y, int size )
    {
        x = std::abs( x - size / 2 );
        y = std::abs( y - size / 2 );
        return x <= 2 && y <= 2 && x + y < 4;
    }

    // The streets come first, like in a real city: straight ones from side to side, with blocks
    // of buildings between them. Then some blocks join over a street, others get a park.
    std::vector< Use > MakePlan( Terrain terrain, gSeedRandom & random )
    {
        // where streets may run, for each terrain; the same from both ends
        static std::vector< std::vector< int > > const lines[ TerrainCount ] =
        {
            { { 3, 7, 11 }, { 2, 5, 9, 12 }, { 3, 6, 8, 11 }, { 4, 7, 10 } },
            { { 3, 7 }, { 2, 5, 8 } },
            { { 3, 7 }, { 2, 5, 8 }, { 3, 5, 7 } },
            { { 3, 7 }, { 2, 5, 8 }, { 5 } },
            { { 2, 6, 10 } },
        };
        // out of 100: stretches of street that are built over, blocks that are parks
        static int const closed[ TerrainCount ] = { 38, 12, 12, 0, 18 }, parks[ TerrainCount ] = { 0, 14, 12, 0, 0 };

        int const n = s_weights[ terrain ].size;
        std::vector< std::vector< int > > const & choices = lines[ terrain ];
        int const count = choices.size(), first = random.Range( 0, count - 1 );
        // (not the same both ways if that would leave only a cross)
        std::vector< int > const & columns = choices[ first ];
        std::vector< int > const & rows = choices[ columns.size() == 1 ? random.Range( 0, count - 2 ) : random.Range( 0, count - 1 ) ];
        std::vector< char > column( n, 0 ), row( n, 0 );
        column[0] = column[ n - 1 ] = row[0] = row[ n - 1 ] = 1;
        for ( int c: columns )
        {
            column[c] = 1;
        }
        for ( int c: rows )
        {
            row[c] = 1;
        }

        std::vector< Use > plan( n * n, Block );
        for ( int c = 0; c < n * n; ++c )
        {
            int const x = c % n, y = c / n;
            if ( x == 0 || y == 0 || x == n - 1 || y == n - 1 || ( terrain == Plaza && InPlaza( x, y, n ) ) )
            {
                plan[c] = Ground;
            }
            else if ( column[x] || row[y] )
            {
                plan[c] = Way;
            }
        }

        // from crossing to crossing
        auto exits = [&]( int c )
        {
            int open = 0;
            for ( int d = 0; d < 4; ++d )
            {
                open += plan[ c + s_dy[d] * n + s_dx[d] ] != Block;
            }
            return open;
        };
        for ( int start = 0; start < n * n / 2; ++start )
        {
            int const x = start % n, y = start / n;
            if ( !column[x] || !row[y] )
            {
                continue;
            }
            for ( int d = 0; d < 2; ++d )
            {
                std::vector< int > stretch;
                int cx = x + s_dx[d], cy = y + s_dy[d];
                while ( cx < n && cy < n && !( column[cx] && row[cy] ) )
                {
                    stretch.push_back( cy * n + cx );
                    cx += s_dx[d];
                    cy += s_dy[d];
                }
                if ( cx >= n || cy >= n || stretch.empty() || random.Range( 0, 99 ) >= closed[ terrain ] )
                {
                    continue;
                }
                bool fine = true;
                for ( int c: stretch )
                {
                    fine = fine && plan[c] == Way;
                }
                if ( !fine )
                {
                    continue;
                }
                std::vector< Use > const before = plan;
                for ( int c: stretch )
                {
                    plan[c] = plan[ n * n - 1 - c ] = Block;
                }
                // no dead ends: at both ends of it, streets have to go on
                int const ends[4] = { start, cy * n + cx, n * n - 1 - start, n * n - 1 - cy * n - cx };
                for ( int c: ends )
                {
                    fine = fine && ( plan[c] == Ground || exits( c ) >= 2 );
                }
                if ( !fine )
                {
                    plan = before;
                }
            }
        }

        for ( int start = 0; start < n * n / 2; ++start )
        {
            // the first cell of a block
            if ( plan[ start ] != Block || plan[ start - 1 ] == Block || plan[ start - n ] == Block || random.Range( 0, 99 ) >= parks[ terrain ] )
            {
                continue;
            }
            std::vector< int > block( 1, start );
            std::vector< Use > const before = plan;
            plan[ start ] = plan[ n * n - 1 - start ] = Way;
            for ( size_t i = 0; i < block.size(); ++i )
            {
                for ( int d = 0; d < 4; ++d )
                {
                    int const next = block[i] + s_dy[d] * n + s_dx[d];
                    if ( plan[ next ] == Block )
                    {
                        plan[ next ] = plan[ n * n - 1 - next ] = Way;
                        block.push_back( next );
                    }
                }
            }
            if ( block.size() > 6 )
            {
                plan = before;
            }
        }
        return plan;
    }

    // everything on the ground that can't be reached from the ring road gets solid, decks no
    // ramp leads to go away. Returns the number of cells changed
    int Repair( Zone & zone, std::vector< Piece > const & pieces, std::vector< int > const & chosen )
    {
        int const n = zone.size;
        int changed = 0;
        std::vector< char > seen( n * n, 0 );
        std::vector< int > queue;
        for ( int start = 0; start < n * n; ++start )
        {
            if ( seen[ start ] || zone.cells[ start ].floor == 0 )
            {
                continue;
            }
            std::vector< int > part( 1, start );
            seen[ start ] = 1;
            bool reached = false;
            for ( size_t i = 0; i < part.size(); ++i )
            {
                int const c = part[i];
                Piece const & piece = pieces[ chosen[c] ];
                reached = reached || ( piece.cell.kind == Ramp && piece.cell.floor == 1 );
                for ( int d = 0; d < 4; ++d )
                {
                    int const next = c + s_dy[d] * n + s_dx[d];
                    if ( ( piece.sockets[d] == Floor1 || piece.sockets[d] == Floor2 ) && !seen[ next ] )
                    {
                        seen[ next ] = 1;
                        part.push_back( next );
                    }
                }
            }
            if ( !reached )
            {
                for ( int c: part )
                {
                    zone.cells[c] = Cell();
                    ++changed;
                }
            }
        }

        seen.assign( n * n, 0 );
        queue.assign( 1, 0 );
        seen[0] = 1;
        for ( size_t i = 0; i < queue.size(); ++i )
        {
            for ( int d = 0; d < 4; ++d )
            {
                int const x = queue[i] % n + s_dx[d], y = queue[i] / n + s_dy[d];
                if ( x >= 0 && y >= 0 && x < n && y < n && !seen[ y * n + x ] && zone.At( x, y ).kind != Building )
                {
                    seen[ y * n + x ] = 1;
                    queue.push_back( y * n + x );
                }
            }
        }
        for ( int c = 0; c < n * n; ++c )
        {
            if ( !seen[c] && zone.cells[c].kind != Building )
            {
                zone.cells[c] = Cell();
                zone.cells[c].kind = Building;
                ++changed;
            }
        }
        return changed;
    }

    // how well a zone shows its terrain
    int Score( Zone const & zone, Terrain terrain, int repaired )
    {
        int const n = zone.size;
        int bends = 0, longest = 0, straight = 0, high = 0, touching = 0;
        auto open = [&]( int x, int y ) { return x > 0 && y > 0 && x < n - 1 && y < n - 1 && zone.At( x, y ).kind != Building; };
        for ( int y = 1; y < n - 1; ++y )
        {
            int runX = 0, runY = 0;
            for ( int x = 1; x < n - 1; ++x )
            {
                runX = open( x, y ) ? runX + 1 : 0;
                runY = open( y, x ) ? runY + 1 : 0;
                longest = std::max( longest, std::max( runX, runY ) );
                straight += ( runX == n - 2 ) + ( runY == n - 2 );
                if ( !open( x, y ) )
                {
                    continue;
                }
                bool const ns = open( x, y - 1 ) || open( x, y + 1 ), ew = open( x - 1, y ) || open( x + 1, y );
                bends += ns && ew;
                high += zone.At( x, y ).floor == 2;
                // under a deck next to a building, bridges look like they join it
                for ( int d = 0; d < 4; ++d )
                {
                    touching += zone.At( x, y ).kind == Bridge && zone.At( x + s_dx[d], y + s_dy[d] ).kind == Building;
                }
            }
        }
        int const inside = ( n - 2 ) * ( n - 2 ), solid = zone.Count( Building );
        int const ramps = zone.Count( Ramp ), decks = zone.Count( Deck ), bridges = zone.Count( Bridge );
        int score = -repaired * 2;
        auto near = [&]( int value, int want ) { return -std::abs( value - want ); };
        switch ( terrain )
        {
        case Alleys:
            score += bends * 2 - longest * 6 + near( solid * 100 / inside, 45 );
            break;
        case Levels:
            score += std::min( ramps, 14 ) * 4 + std::min( decks, 26 ) + std::min( high, 12 ) * 3 + near( solid, 28 ) * 2;
            break;
        case Bridges:
            score += std::min( bridges, 20 ) * 5 + touching + near( ramps, 8 ) * 4 + near( solid, 32 ) * 2;
            break;
        case Avenues:
            score += std::min( straight, 4 ) * 15;
            break;
        default:
            score += bends - longest + near( solid * 100 / inside, 45 );
            break;
        }
        return score;
    }

    // every block is made of buildings that lean on each other, of one or two cells each
    void SetHeights( Zone & zone, Weights const & w, unsigned int seed )
    {
        int const n = zone.size;
        gSeedRandom random( seed * 7919u + 13 );
        for ( int c = 0; c <= n * n / 2; ++c )
        {
            Cell & cell = zone.cells[c];
            if ( cell.kind != Building )
            {
                continue;
            }
            // (floors of three meters, and a bit of wall above the last windows)
            cell.height = random.Range( w.low / 3, w.high / 3 ) * 3 + 1;
            cell.lot = random.Range( 1, 1 << 20 ) * 2;
            // (never the same one twice, so buildings are not longer than two cells)
            for ( int next: { c - 1, c - n } )
            {
                Cell const & other = zone.cells[ next ];
                bool const alone = other.kind == Building && zone.cells[ next - 1 ].lot != other.lot && zone.cells[ next - n ].lot != other.lot &&
                                   zone.cells[ next - n + 1 ].lot != other.lot;
                if ( alone && random.Range( 0, 99 ) < 45 )
                {
                    cell.height = other.height;
                    cell.lot = other.lot;
                    break;
                }
            }
        }
        // (the same for both halves)
        for ( int c = 0; c < n * n / 2; ++c )
        {
            Cell & other = zone.cells[ n * n - 1 - c ];
            other.height = zone.cells[c].height;
            other.lot = zone.cells[c].lot ? zone.cells[c].lot + 1 : 0;
        }
    }

    // the outlines of the blocks, building by building. A wall ends wherever another one touches it, so walls only
    // ever meet at their ends
    void MakeWalls( Zone & zone )
    {
        int const n = zone.size;
        auto solid = [&]( int x, int y ) { return x >= 0 && y >= 0 && x < n && y < n && zone.At( x, y ).kind == Building; };
        for ( int across = 0; across < 2; ++across )
        {
            // across 0: walls from west to east, on the south side of row 'line'
            auto cell = [&]( int along, int line ) { return across ? solid( line, along ) : solid( along, line ); };
            auto lot = [&]( int along, int line ) { return across ? zone.At( line, along ).lot : zone.At( along, line ).lot; };
            for ( int line = 1; line < n; ++line )
            {
                int begin = -1;
                for ( int i = 0; i <= n; ++i )
                {
                    bool const wall = i < n && cell( i, line ) != cell( i, line - 1 );
                    bool const crossing = i > 0 && i < n && ( cell( i, line ) != cell( i - 1, line ) || cell( i, line - 1 ) != cell( i - 1, line - 1 ) ||
                                                              lot( i, line ) != lot( i - 1, line ) || lot( i, line - 1 ) != lot( i - 1, line - 1 ) );
                    if ( begin >= 0 && ( !wall || crossing ) )
                    {
                        int const row = cell( begin, line ) ? line : line - 1;
                        int const inside = across ? begin * n + row : row * n + begin, height = zone.cells[ inside ].height;
                        double const a = begin * zone.cell, b = i * zone.cell, c = line * zone.cell;
                        zone.walls.push_back( across ? Wall{ c, a, c, b, height, inside } : Wall{ a, c, b, c, height, inside } );
                        begin = -1;
                    }
                    if ( wall && begin < 0 )
                    {
                        begin = i;
                    }
                }
            }
        }
    }

    void AddSurface( std::string & text, double const corners[4][3] )
    {
        if ( !text.empty() )
        {
            text += ";";
        }
        for ( int i = 0; i < 4; ++i )
        {
            char buf[64];
            std::snprintf( buf, sizeof( buf ), "%s%.2f,%.2f,%g", i ? "/" : "", corners[i][0], corners[i][1], corners[i][2] );
            text += buf;
        }
    }

    // a strip across a cell in direction d, with its heights at the beginning and at the end
    void AddStrip( std::string & text, double x, double y, int d, double halfLength, double halfWidth, double z0, double z1 )
    {
        double const ax = s_dx[d] * halfLength, ay = s_dy[d] * halfLength;
        double const bx = -s_dy[d] * halfWidth, by = s_dx[d] * halfWidth;
        double const corners[4][3] =
        {
            { x - ax - bx, y - ay - by, z0 }, { x + ax - bx, y + ay - by, z1 },
            { x + ax + bx, y + ay + by, z1 }, { x - ax + bx, y - ay + by, z0 },
        };
        AddSurface( text, corners );
    }

    void MakeSurfaces( Zone & zone, Terrain terrain )
    {
        int const n = zone.size;
        double const half = zone.cell / 2;
        for ( int y = 0; y < n; ++y )
        {
            for ( int x = 0; x < n; ++x )
            {
                Cell const & cell = zone.At( x, y );
                double const mx = ( x + .5 ) * zone.cell, my = ( y + .5 ) * zone.cell;
                double const top = cell.floor * s_floorHeight;
                switch ( cell.kind )
                {
                case Deck:
                    AddStrip( zone.surfaces, mx, my, 0, half, half, top, top );
                    break;
                case Bridge:
                    AddStrip( zone.surfaces, mx, my, cell.side, half, half * .55, top, top );
                    break;
                case Ramp:
                    AddStrip( zone.surfaces, mx, my, cell.side, half, half * .7, top - s_floorHeight, top );
                    break;
                default:
                    break;
                }
            }
        }
        if ( terrain == Plaza )
        {
            // a shallow bowl, like a shell
            double const outer = zone.cell * 1.9, inner = zone.cell * .8, m = 250;
            double const floor[4][3] = { { m - inner, m - inner, -3 }, { m + inner, m - inner, -3 }, { m + inner, m + inner, -3 }, { m - inner, m + inner, -3 } };
            AddSurface( zone.surfaces, floor );
            for ( int i = 0; i < 4; ++i )
            {
                double const sx[4] = { -1, 1, 1, -1 }, sy[4] = { -1, -1, 1, 1 };
                int const j = ( i + 1 ) % 4;
                double const side[4][3] =
                {
                    { m + sx[i] * outer, m + sy[i] * outer, 0 }, { m + sx[j] * outer, m + sy[j] * outer, 0 },
                    { m + sx[j] * inner, m + sy[j] * inner, -3 }, { m + sx[i] * inner, m + sy[i] * inner, -3 },
                };
                AddSurface( zone.surfaces, side );
            }
        }
    }

    // where the first one starts: on the ground, with a long way straight ahead
    void FindStarts( Zone & zone, Terrain terrain, gSeedRandom & random )
    {
        int const n = zone.size;
        int bestX = 0, bestY = 1, bestD = 0, best = -1;
        auto ground = [&]( int x, int y )
        {
            return x >= 0 && y >= 0 && x < n && y < n && zone.At( x, y ).kind != Building && zone.At( x, y ).kind != Ramp &&
                   !( terrain == Plaza && InPlaza( x, y, n ) );
        };
        for ( int y = 0; y < n; ++y )
        {
            for ( int x = 0; x < n; ++x )
            {
                for ( int d = 0; d < 4; ++d )
                {
                    int run = 0;
                    while ( run < 6 && ground( x + s_dx[d] * run, y + s_dy[d] * run ) )
                    {
                        ++run;
                    }
                    if ( run < 3 || zone.At( x, y ).floor )
                    {
                        continue;
                    }
                    // not too close to the other one, and not away from them
                    int const cx = n / 2 - x, cy = n / 2 - y, away = std::max( std::abs( cx ), std::abs( cy ) );
                    int const towards = s_dx[d] * cx + s_dy[d] * cy;
                    int const score = run * 4 - std::abs( away * 10 / n - 3 ) * 6 + ( towards > 0 ? 6 : towards < 0 ? -12 : 0 ) + random.Range( 0, 3 );
                    if ( score > best )
                    {
                        best = score;
                        bestX = x;
                        bestY = y;
                        bestD = d;
                    }
                }
            }
        }
        zone.starts[0] = Start{ ( bestX + .5 ) * zone.cell, ( bestY + .5 ) * zone.cell, s_dx[ bestD ], s_dy[ bestD ] };
        zone.starts[1] = Start{ 500 - zone.starts[0].x, 500 - zone.starts[0].y, -s_dx[ bestD ], -s_dy[ bestD ] };
    }
}

int gCityGen::Zone::Count( Kind kind ) const
{
    int count = 0;
    for ( Cell const & cell: cells )
    {
        count += cell.kind == kind;
    }
    return count;
}

gCityGen::Zone gCityGen::Generate( Terrain terrain, unsigned int seed )
{
    static std::vector< Piece > const pieces = MakePieces();
    Weights const & weights = s_weights[ terrain ];
    int const n = weights.size;
    gSeedRandom random( seed * 2654435761u + terrain * 40503u + 1 );
    Collapse collapse( pieces, terrain, random );

    // the best of some tries (most of them don't get stuck)
    Zone best;
    int bestScore = -1000000;
    std::vector< int > chosen;
    for ( int attempt = 0, good = 0; good < 24 && attempt < 400; ++attempt )
    {
        if ( !collapse.Run( MakePlan( terrain, random ), chosen ) )
        {
            continue;
        }
        ++good;
        Zone zone;
        zone.size = n;
        zone.cell = 500.0 / n;
        for ( int c: chosen )
        {
            zone.cells.push_back( pieces[c].cell );
        }
        int const repaired = Repair( zone, pieces, chosen );
        int const score = Score( zone, terrain, repaired );
        if ( score > bestScore )
        {
            bestScore = score;
            best = zone;
        }
    }
    if ( best.cells.empty() )
    {
        // never seen; an open field still works
        best.size = n;
        best.cell = 500.0 / n;
        best.cells.assign( n * n, Cell() );
    }

    SetHeights( best, weights, seed );
    MakeWalls( best );
    MakeSurfaces( best, terrain );
    FindStarts( best, terrain, random );
    return best;
}
