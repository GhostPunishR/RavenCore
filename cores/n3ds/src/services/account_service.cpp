#include "services/account_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr auto no_account = result::nothing_there(result::Module::act);

// Identifiant de seize octets, propre à la console et au programme.
void reply_identifier(Request& request, std::uint32_t program) {
    request.reply(result::success, 5);
    request.set(2, 0x5261'7665U);
    request.set(3, 0x6e33'4453U);
    request.set(4, program);
    request.set(5, ~program);
}

} // namespace

void AccountService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:                                                       // Initialize
    case 0x03:                                                       // GetLastResponseResult
    case 0x04:                                                       // Cancel
    case 0x0a:                                                       // SetIsApplicationUpdateRequired
    case 0x10: return request.reply(result::success);                // Save
    case 0x02: return request.reply_zeros(1);                        // ResultToErrorCode
    case 0x05:                                                       // GetCommonInfo : aucun compte
        request.clear(request.lent_buffer(3));
        return request.reply(result::success, 1, 2);
    case 0x06:                                                       // GetAccountInfo
        request.clear(request.lent_buffer(4));
        return request.reply(result::success, 1, 2);
    case 0x0d: return reply_identifier(request, request.word(1));    // GenerateUuid
    case 0x0e: return reply_identifier(request, request.word(2));    // GetUuid
    case 0x11: return request.reply_zeros(2);                        // GetTransferableId
    // Demandes au réseau : leur résultat, lu ensuite, est absent.
    case 0x0b:                                                       // AcquireEulaList
    case 0x0c:                                                       // AcquireTimezoneList
    case 0x12:                                                       // AcquireNexServiceToken
    case 0x14:                                                       // AcquireIndependentServiceToken
    case 0x16:                                                       // AcquireAccountInfo
    case 0x17:                                                       // AcquireAccountIdByPrincipalId
    case 0x18:                                                       // AcquirePrincipalIdByAccountId
    case 0x19:                                                       // AcquireMii
    case 0x1a:                                                       // AcquireAccountInfoRaw
    case 0x1d:                                                       // InquireMailAddressAvailability
    case 0x1e:                                                       // AcquireEula
    case 0x1f:                                                       // AcquireEulaLanguageList
    case 0x20: return request.finish_at_once();                      // AcquireIndependentServiceTokenV2
    case 0x07:                                                       // GetAsyncResult
    case 0x08:                                                       // GetMiiImage
    case 0x0f:                                                       // FindSlotNoByUuid
    case 0x13:                                                       // GetNexServiceToken
    case 0x15:                                                       // GetIndependentServiceToken
    case 0x1c:                                                       // GetCachedIndependentServiceToken
    case 0x21:                                                       // GetIndependentServiceTokenV2
    case 0x22: return request.reply(no_account);                     // GetCachedIndependentServiceTokenV2
    default: return request.unsupported("act:u");
    }
}

} // namespace ravenemu::n3ds
