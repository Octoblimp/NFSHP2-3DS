// playersplit -- see player.h. In a file of its own, so that a checker with
// players of its own can build it.

#include "player.h"

#include "car.h"
#include "race.h"

int32_t players_split_ai(int32_t numAICars, struct Player **first,
                         struct Player **last)
{
    struct Player *in[PLAYER_MAX];
    int32_t half = numAICars / 2;
    int32_t i, k, n = 0;

    for (i = 0; i < PlayerNumPlayers; i++) {
        struct Player *p = PlayerPlayersByIndex[i];

        for (k = n++; k > 0; k--) {
            if (in[k - 1]->MyCar->pRacingCar->RacePosition
                <= p->MyCar->pRacingCar->RacePosition)
                break;
            in[k] = in[k - 1];
        }
        in[k] = p;
    }
    for (i = 0; i < n; i++)
        if (!(half < in[i]->MyCar->pRacingCar->RacePosition))
            half++;
    *first = in[0];
    *last = in[n - 1];
    return half;
}
