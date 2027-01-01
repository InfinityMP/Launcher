#include "core/games/OtherServersPlay.h"

#include <system_error>
#include <utility>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

std::unique_ptr<OtherServersPlay> OtherServersPlay::Of(const fs::path &data_dir) {
    return std::make_unique<OtherServersPlay>(std::make_shared<shares::SystemSecrets>(data_dir / "game-accounts", "infinity-launcher game account"));
}

WebAccount *OtherServersPlay::AccountOf(const OtherServers::Server &server) {
    if (!server.sign_in) return nullptr;
    const WebSignIn &how = *server.sign_in;
    // by every address it goes to: a game that names another's service with one address of its own gets none of that session
    const std::string key = how.page + "\t" + how.refresh + "\t" + how.ticket + "\t" + how.sign_out;
    const std::lock_guard lock(mutex_);
    auto &account = accounts_[key];
    if (!account) account = std::make_unique<WebAccount>(server.name, how, secrets_, key, post_);
    return account.get();
}

OtherServersPlay::Start OtherServersPlay::Prepare(system::ProcessSpec &spec, const InstallFacts &facts, const OtherServers::Server &server) {
    Placeholders places = facts.Places();
    const auto tell = [&](const std::map<std::string, std::string> &env) {
        for (const auto &[name, value] : env) spec.env[name] = places.Expand(value);
    };
    Start start;
    WebAccount *account = AccountOf(server);
    if (!account) {
        tell(server.env);
        return start;
    }
    const fs::path file = places.Path(server.sign_in->ticket_file);
    places.Set("ticket_file", platform::ToUtf8(file));
    const WebAccount::Ticket ticket = account->NewTicket();
    if (ticket.signed_out) {
        std::error_code ec;
        fs::remove(file, ec); // the one from before is no longer the player's to use
    }
    if (ticket.text.empty() || !WriteTicket(file, ticket.text)) {
        tell(server.env_offline);
        start.offline = OfflineStart{server.name, ticket.signed_out ? OfflineStart::Why::SignedOut : OfflineStart::Why::NoAnswer};
        log::Info("play: no ticket from {}, the game starts offline", server.name);
        return start;
    }
    tell(server.env);
    start.keep = [this, account, file, first = ticket.next](TicketKeeper::Running running) {
        const auto next = [account]() -> std::optional<TicketKeeper::Ticket> {
            WebAccount::Ticket t = account->NewTicket();
            return t.text.empty() ? std::nullopt : std::optional(TicketKeeper::Ticket{std::move(t.text), t.next});
        };
        keeper_.Start(next, first, file, std::move(running));
    };
    log::Info("play: signed in to {}, the game starts online there", server.name);
    return start;
}

} // namespace infinity::core::games
