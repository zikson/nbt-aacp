// tel_forward.hpp - whether the controller's TEL key opens the phone's own Phone app ("Forward buttons", nbt_knob).
//
// "TEL opens Phone app (no phone in iDrive)" (tel-to-carplay) forwards TEL only while no telephone is connected in
// iDrive: with one, TEL stays with iDrive's Telephone menu. On a car whose phone is always iDrive's hands-free telephone
// as well, that row never forwards. "TEL also with phone in iDrive (Android Auto)" (tel-aa-with-phone, under it, only
// with that row ticked) forwards it in an Android Auto session anyway, by the same redirect as MEDIA and NAV (Android
// Auto's key TEL 65540: its dialer). Never during a call in the car (a call connection in the car's table, nbt_knob's
// callState): TEL stays with iDrive then, which has the call. CarPlay sessions are left as they are.
#pragma once

namespace telfwd {

enum Decision {
    kNone,        // the row unticked: TEL is iDrive's, nothing to say
    kTelephone,   // a telephone in iDrive: TEL is iDrive's ("leaving TEL to iDrive")
    kCall,        // tel-aa-with-phone, but a call in the car: TEL is iDrive's
    kForward      // to the phone's own Phone app (redirectKey; without a session it is iDrive's after all)
};

// row: tel-to-carplay ticked; withPhone: tel-aa-with-phone ticked; telephone: a telephone connected in iDrive;
// session: a session runs; carPlay: it is CarPlay's; call: a call in the car
inline Decision decide(bool row, bool withPhone, bool telephone, bool session, bool carPlay, bool call) {
    if (!row) return kNone;
    if (!telephone) return kForward;                                  // as before
    if (!withPhone || !session || carPlay) return kTelephone;        // as before
    return call ? kCall : kForward;
}

}  // namespace telfwd
