#include "services/friends_service.hpp"

#include "services/owner_profile.hpp"
#include "services/request.hpp"

#include <cstring>

namespace ravenemu::n3ds {

namespace {

constexpr auto offline = result::nothing_there(result::Module::friends);

// Nom du propriétaire, dans les mots de la réponse.
void owner_screen_name(Request& request) {
    constexpr auto name = owner_name_utf16<24>();  // onze caractères, plus le remplissage
    request.reply(result::success, 1 + name.size() / 4);
    for (unsigned index = 0; index < name.size() / 4; ++index) {
        std::uint32_t word = 0;
        std::memcpy(&word, name.data() + index * 4U, 4);
        request.set(index + 2, word);
    }
}

} // namespace

// Les tailles des réponses viennent des structures de libctru (frd.h).
void FriendsService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:                                          // HasLoggedIn
    case 0x02: return request.reply_zeros(1);           // IsOnline
    case 0x03: return request.finish_at_once();         // Login
    case 0x05: return request.reply_zeros(4);           // GetMyFriendKey : aucune
    case 0x06: return request.reply_zeros(3);           // GetMyPreference
    case 0x07: return request.reply_zeros(2);           // GetMyProfile
    case 0x09: return owner_screen_name(request);       // GetMyScreenName
    case 0x0a: return request.reply_zeros(24);          // GetMyMii
    case 0x0b: return request.reply_zeros(1);           // GetMyLocalAccountId
    case 0x0c:                                          // GetMyPlayingGame
    case 0x0d: return request.reply_zeros(4);           // GetMyFavoriteGame
    case 0x0e: return request.reply_zeros(1);           // GetMyNcPrincipalId
    case 0x0f: return request.reply_zeros(9);           // GetMyComment
    case 0x11: return request.reply_zeros(1);           // GetFriendKeyList : liste vide
    case 0x08:                                          // GetMyPresence
    case 0x10:                                          // GetMyPassword
    // Personne n'est dans la liste : les renseignements demandés sont vides.
    case 0x12:                                          // GetFriendPresence
    case 0x13:                                          // GetFriendScreenName
    case 0x15:                                          // GetFriendProfile
    case 0x16:                                          // GetFriendRelationship
    case 0x17:                                          // GetFriendAttributeFlags
    case 0x19:                                          // GetFriendFavoriteGame
    case 0x1c:                                          // UnscrambleLocalFriendCode
    case 0x31:                                          // GetFriendComment
        request.clear(request.reply_buffer(0));
        return request.reply(result::success, 1, 2);
    case 0x14:                                          // GetFriendMii
    case 0x18:                                          // GetFriendPlayingGame
        request.clear(request.lent_buffer(4));
        return request.reply(result::success, 1, 2);
    case 0x1a:                                          // GetFriendInfo
        request.clear(request.lent_buffer(6));
        return request.reply(result::success, 1, 2);
    case 0x1b: return request.reply_zeros(1);           // IsInFriendList
    case 0x04:                                          // Logout
    case 0x1d:                                          // UpdateGameModeDescription
    case 0x1e:                                          // UpdateMyPresence
    case 0x1f:                                          // SendInvitation
    case 0x20:                                          // AttachToEventNotification : aucune annonce
    case 0x21:                                          // SetNotificationMask
    case 0x2f:                                          // AllowHalfAwake
    case 0x32:                                          // SetClientSdkVersion
        return request.reply(result::success);
    case 0x22:                                          // GetEventNotification
    case 0x24:                                          // PrincipalIdToFriendCode
    case 0x2e: return request.reply_zeros(2);           // GetServerTimeDifference
    case 0x25:                                          // FriendCodeToPrincipalId
    case 0x26:                                          // IsValidFriendCode
    case 0x27: return request.reply_zeros(1);           // ResultToErrorCode
    case 0x28:                                          // RequestGameAuthentication
    case 0x2a:                                          // RequestServiceLocator
    case 0x2c: return request.finish_at_once();         // DetectNatProperties
    case 0x23:                                          // GetLastResponseResult
    case 0x29:                                          // GetGameAuthenticationData
    case 0x2b:                                          // GetServiceLocatorData
    case 0x2d:                                          // GetNatProperties
    case 0x36: return request.reply(offline);           // GetExtendedNatProperties
    default: return request.unsupported("frd:u");
    }
}

} // namespace ravenemu::n3ds
