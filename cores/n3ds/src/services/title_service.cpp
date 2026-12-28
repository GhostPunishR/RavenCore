#include "services/title_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr auto not_installed = result::nothing_there(result::Module::am);

// Ce que le programme demande sur des titres qu'il nomme : rien s'il n'en
// nomme aucun, sinon ils ne sont pas installés.
void describe(Request& request, std::uint32_t count) { request.reply(count == 0 ? result::success : not_installed); }

} // namespace

void TitleService::handle(Request& request) {
    switch (request.command()) {
    case 0x0001:                                 // GetNumPrograms
    case 0x0002:                                 // GetProgramList
    case 0x0008:                                 // GetNumTickets
    case 0x0009:                                 // GetTicketList
    case 0x000b:                                 // GetNumPendingTitles
    case 0x000c:                                 // GetPendingTitleList
    case 0x000f:                                 // GetNumImportContentContexts
    case 0x0010:                                 // GetImportContentContextList
    case 0x0013:                                 // NeedsCleanup
    case 0x0021:                                 // GetPersonalizedTicketInfos
    case 0x0023:                                 // GetNumImportTitleContexts
    case 0x0024:                                 // GetImportTitleContextList
    case 0x002a:                                 // GetNumExistingContentInfos
    case 0x002b:                                 // ListExistingContentInfos
    case 0x1001:                                 // GetDLCContentInfoCount
    case 0x1003:                                 // ListDLCContentInfos
    case 0x1006:                                 // GetDLCOrLicenseNumTickets
    case 0x1007:                                 // ListDLCOrLicenseTicketInfos
    case 0x1009:                                 // IsDLCTitleInUse
    case 0x100b:                                 // GetNumExistingDLCContentInfos
    case 0x100c: return request.reply_zeros(1);  // ListExistingDLCContentInfos
    case 0x1008: return request.reply_zeros(2);  // GetDLCOrLicenseItemRights
    case 0x0014:                                 // DoCleanup
    case 0x0015:                                 // DeleteAllPendingTitles
    case 0x0016:                                 // DeleteAllTemporaryTitles
    case 0x001f:                                 // DeleteAllExpiredTitles
        return request.reply(result::success);
    case 0x0019:  // QueryAvailableExternalTitleDatabase
    case 0x100a:
        request.reply(result::success, 2);
        return request.set(2, 1);
    case 0x0003:                                             // GetTitleInfo
    case 0x002c:                                             // GetTitleInfosIgnorePlatform
    case 0x1005:                                             // GetDLCTitleInfos
    case 0x100d: return describe(request, request.word(2));  // GetPatchTitleInfos
    case 0x000d:                                             // GetPendingTitleInfo
    case 0x0026:                                             // GetTicketLimitInfo
    case 0x0027: return describe(request, request.word(1));  // GetDemoLaunchInfo
    case 0x1002: return describe(request, request.word(4));  // FindDLCContentInfos
    case 0x0004:                                             // DeleteUserTitle
    case 0x0005:                                             // GetTitleProductCode
    case 0x0006:                                             // GetTitleExtDataId
    case 0x0007:                                             // DeleteTicket
    case 0x000e:                                             // DeletePendingTitle
    case 0x0025:                                             // CheckContentRights
    case 0x002d:                                             // CheckContentRightsIgnorePlatform
    case 0x0410:                                             // DeleteTitle
    case 0x1004:                                             // DeleteDLCContents
        return request.reply(not_installed);
    default: return request.unsupported("am");
    }
}

} // namespace ravenemu::n3ds
