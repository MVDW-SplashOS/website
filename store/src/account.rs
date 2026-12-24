//! The Account page: the rows of Settings. The session lasts as long as the
//! tab, or longer when somebody wants that.

use adw::prelude::*;
use glib::translate::*;
use splash_account::{Account, Host, Me, Session};
use std::cell::RefCell;
use std::ffi::{c_char, CStr, CString};
use std::rc::Rc;

extern "C" {
    // library.js; what they give is ours to free
    fn site_js_keep(text: *const c_char);
    fn site_js_kept() -> *mut c_char;
    fn site_js_browser() -> *mut c_char;
    fn site_js_phone() -> i32;
    fn site_js_stay(on: i32);
}

struct Page {
    server: String,
}

fn given(p: *mut c_char) -> String {
    // malloc is that of GLib here
    let s: glib::GString = unsafe { from_glib_full(p) };
    s.to_string()
}

/// What this browser is called.
pub fn browser() -> String {
    given(unsafe { site_js_browser() })
}

/// A phone or a tablet: no SplashOS to open anything on.
pub fn is_phone() -> bool {
    unsafe { site_js_phone() != 0 }
}

thread_local! {
    static ACCOUNT: RefCell<Option<Rc<Account>>> = const { RefCell::new(None) };
}

/// The one of this page: signing in in the Store is signing in everywhere.
pub fn account(server: &str) -> Rc<Account> {
    ACCOUNT.with_borrow_mut(|a| a.get_or_insert_with(|| {
        splash_ui::style(splash_account::STYLE);
        Account::new(Rc::new(Page { server: server.into() }))
    }).clone())
}

/// Who is signed in in this browser, at this server.
pub fn session(server: &str) -> Option<Session> {
    Session::from_text(&given(unsafe { site_js_kept() })).filter(|s| s.server == server)
}

impl Host for Page {
    fn server(&self) -> String {
        self.server.clone()
    }
    fn me(&self) -> Me {
        Me { name: browser(), browser: true }
    }
    fn load(&self) -> Option<Session> {
        session(&self.server)
    }
    fn save(&self, s: Option<&Session>) {
        let text = CString::new(s.map(Session::to_text).unwrap_or_default()).unwrap_or_default();
        unsafe { site_js_keep(text.as_ptr()) }
    }
    // a phone is somebody's own, a computer may be of a library
    fn stays(&self) -> Option<bool> {
        Some(is_phone())
    }
    fn stay(&self, on: bool) {
        unsafe { site_js_stay(on.into()) }
    }
}

/// # Safety
/// `server` is a string.
#[no_mangle]
pub unsafe extern "C" fn site_account_new(server: *const c_char) -> *mut gtk::ffi::GtkWidget {
    gtk::init().expect("the site has started GTK");
    let server = CStr::from_ptr(server).to_string_lossy().trim_end_matches('/').to_string();
    let account = account(&server);
    let page = adw::PreferencesPage::new();
    for g in [&account.who, &account.devices, &account.safety] {
        page.add(g);
    }
    account.refresh();
    let over = adw::ToastOverlay::new();
    over.set_child(Some(&page));
    over.upcast::<gtk::Widget>().to_glib_full()
}
