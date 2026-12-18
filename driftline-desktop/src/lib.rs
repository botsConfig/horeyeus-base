//! Driftline: goudp:// end-to-end encrypted chat. The protocol, crypto and
//! network parts are a port of goweb/udpchat and stay wire-compatible with it.

pub mod call;
pub mod calls;
pub mod chat;
pub mod e2e;
pub mod net;
pub mod store;
pub mod wire;
pub mod update;
pub mod meshnode;
