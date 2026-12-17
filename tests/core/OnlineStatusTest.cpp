// The portal's public status, read into the network's games.
#include <doctest/doctest.h>

#include "core/online/OnlineStatus.h"

using namespace infinity::core::online;

TEST_CASE("online: the portal's status gives each game's players and servers") {
    const auto games = ParseStatus(R"({"updated":1,"online":12,"games":[
        {"id":"mkwmp","title":"Mario Kart World","state":"up","players":7,
         "servers":[{"name":"Infinity Official","address":"mkwrecompmp.anarqz.dev","region":"sa-east","version":"2.0.13",
                     "official":true,"up":true,"players":4,"capacity":50,"queued":0},
                    {"name":"Community server","address":"192.0.2.1:7000","official":false,"up":true,"players":3,"capacity":10}]},
        {"id":"forzamp","state":"idle","players":0,"servers":[]},
        {"title":"no id: skipped"}]})");
    REQUIRE(games);
    CHECK(games->size() == 2);
    const GameOnline &mkw = games->at("mkwmp");
    CHECK(mkw.players == 7);
    CHECK(mkw.state == "up");
    REQUIRE(mkw.servers.size() == 2);
    CHECK(mkw.servers[0].official);
    CHECK(mkw.servers[0].capacity == 50);
    CHECK_FALSE(mkw.servers[1].official);
    CHECK(games->at("forzamp").servers.empty());
    CHECK_FALSE(ParseStatus("<html>Under attack</html>"));
    CHECK_FALSE(ParseStatus(R"({"games":"none"})"));
}