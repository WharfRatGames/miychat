
## File transfers (app socket commands)

`msgd` does the transfers in the background, so the app can close mid-transfer.

App -> msgd: `file_send {to,path,cid}`, `file_accept {xid,dir,name?,mode}` (mode 0 refuse if the name exists, 1 keep both, 2 replace),
`file_decline {xid}`, `file_cancel {xid}`, `file_use_relay {xid}` (allow the server relay after `file_p2p_failed`).

msgd -> app: `file_queued {cid,name,size}`, `file_offered {xid,cid,relay_ok}`, `file_offer {xid,from,name,size,sha256}` (also re-sent when an app attaches),
`file_accepted`, `file_declined`, `file_cancelled`, `file_progress {xid,done,total,mode(direct|server),dir(in|out)}`,
`file_p2p_failed {xid,relay_ok}`, `file_done {xid,dir,mode,path?}`, `file_failed {xid|cid,reason,dir}`.
Failure reasons: `bad_path bad_dest bad_name exists no_space empty offline busy read_error write_error bad_checksum timeout cancelled too_big no_such_transfer not_friends`.

How it works: both devices make a one-time X25519 key and swap the public halves through the server; every UDP packet (direct) and every relay chunk is then
sealed with ChaCha20-Poly1305 (Monocypher), so the server only ever sees ciphertext. Direct = UDP hole punching to the friend's LAN address and to the public
address the server saw (same port), with our own small windowed/acknowledged protocol. The receiver checks the SHA-256 from the offer before the file moves into
place. Files can only be sent from, and saved to, folders on the SD card outside `App`, `miyoo`, `RetroArch`, `Emu` and hidden folders (`.miychat` holds your login).
Config: `p2p=0` turns the direct path off (relay only), `p2p_timeout=10` seconds before asking about the relay.
