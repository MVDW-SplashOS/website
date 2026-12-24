//! The Account page: the rows of Settings. The session lasts as long as the tab.

use adw::prelude::*;
use glib::translate::*;
use splash_account::{Account, Host, Me, Session};
use std::ffi::{c_char, CStr, CString};
use std::rc::Rc;

extern "C" {
    // library.js; what they give is ours to free
    fn site_js_keep(text: *const c_char);
    fn site_js_kept() -> *mut c_char;
    fn site_js_browser() -> *mut c_char;
}

struct Page {
    server: String,
}

fn given(p: *mut c_char) -> String {
    // malloc is that of GLib here
    let s: glib::GString = unsafe { from_glib_full(p) };
    s.to_string()
}

impl Host for Page {
    fn server(&self) -> String {
        self.server.clone()
    }
    fn me(&self) -> Me {
        Me { name: given(unsafe { site_js_browser() }), browser: true }
    }
    fn load(&self) -> Option<Session> {
        // not with a server it is not from
        Session::from_text(&given(unsafe { site_js_kept() })).filter(|s| s.server == self.server)
    }
    fn save(&self, s: Option<&Session>) {
        let text = CString::new(s.map(Session::to_text).unwrap_or_default()).unwrap_or_default();
        unsafe { site_js_keep(text.as_ptr()) }
    }
}

/// # Safety
/// `server` is a string.
#[no_mangle]
pub unsafe extern "C" fn site_account_new(server: *const c_char) -> *mut gtk::ffi::GtkWidget {
    gtk::init().expect("the site has started GTK");
    splash_ui::style(splash_account::STYLE);
    let server = CStr::from_ptr(server).to_string_lossy().trim_end_matches('/').to_string();
    let account = Account::new(Rc::new(Page { server }));
    let page = adw::PreferencesPage::new();
    for g in [&account.who, &account.devices, &account.safety] {
        page.add(g);
    }
    account.refresh();
    let over = adw::ToastOverlay::new();
    over.set_child(Some(&page));
    // the rows know it only weakly
    over.connect_destroy(move |_| drop(account.clone()));
    over.upcast::<gtk::Widget>().to_glib_full()
}
