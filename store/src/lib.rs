//! The Apps page: the Store itself, with a server in the place of flatpak.
//! app/main.c puts it in the site. An address after "apps/" is the id of an
//! app, "search", or a category: "in/games".

mod account;

use adw::prelude::*;
use glib::translate::*;
use splash_store_ui::browse::{Around, Browse, Place};
use splash_store_ui::catalog::{Addon, App, Catalog};
use splash_store_ui::front;
use splash_store_ui::grid::CATEGORIES;
use splash_store_ui::shop::{About, Here, Later, News, Shelves, Shop, State};
use splash_account::sync::There;
use splash_account::{ago, Device, Session};
use splash_store_ui::video::{Play, Video};
use std::cell::{Cell, RefCell};
use std::ffi::{c_char, CStr, CString};
use std::rc::Rc;
use std::sync::Arc;

extern "C" {
    /// main.c: the reader went somewhere in the Store
    fn site_store_moved(place: *const c_char, title: *const c_char);
}

struct Web {
    shelves: Shelves,
    server: String,
    /// the server's /store
    base: String,
    asking: Cell<bool>,
    say: RefCell<Option<adw::ToastOverlay>>,
    said: RefCell<Option<adw::Toast>>,
}

impl Web {
    async fn load(self: Rc<Self>) {
        if self.asking.replace(true) {
            return;
        }
        self.loading.set(true);
        self.wrong.replace(None);
        self.tell(News::Catalog, "");
        let me = self.clone();
        glib::spawn_future_local(async move {
            if let Ok((f, _)) = front::load(&format!("{}/front.json", me.base)).await {
                me.set_front(f);
            }
        });
        let index = splash_net::get(&format!("{}/index.xml", self.base)).await;
        self.loading.set(false);
        self.asking.set(false);
        match index.map(String::from_utf8) {
            Ok(Ok(xml)) => self.set_catalog(Catalog::web(&xml, "splashos", &self.base, &self.langs)),
            _ => {
                self.wrong.replace(Some("The apps could not be loaded".into()));
                self.tell(News::Catalog, "");
            }
        }
    }
}

impl Web {
    fn say(&self, text: &str) {
        let toast = adw::Toast::builder().title(text).use_markup(false).build();
        if let Some(last) = self.said.replace(Some(toast.clone())) {
            last.dismiss();
        }
        if let Some(t) = &*self.say.borrow() {
            t.add_toast(toast);
        }
    }

    fn open(&self, id: &str) {
        splash_net::open(&format!("appstream:{id}"), None);
        self.say("On SplashOS this opens in the Store");
    }

    fn name(&self, id: &str) -> String {
        self.catalog.borrow().get(id).map_or(id.into(), |a| a.name.clone())
    }

    /// A question over the Store. `open` is offered where there may be a Store.
    fn question(self: &Rc<Self>, id: &str, title: &str, text: &str) -> adw::AlertDialog {
        let ask = adw::AlertDialog::new(Some(title), Some(text));
        ask.add_response("cancel", "Cancel");
        ask.set_close_response("cancel");
        if !account::is_phone() {
            ask.add_response("open", "Open in the Store");
            let (me, id) = (self.clone(), id.to_string());
            ask.connect_response(Some("open"), move |_, _| me.open(&id));
        }
        ask
    }

    /// Nobody is signed in: that first, and then on.
    fn ask_who(self: &Rc<Self>, id: &str) {
        let Some(over) = self.say.borrow().clone() else { return };
        let ask = self.question(id, &format!("Get {}", self.name(id)), "Sign in with your SplashOS account, and choose the computer to install it on.");
        ask.add_responses(&[("new", "Create Account"), ("in", "Sign In")]);
        ask.set_response_appearance("in", adw::ResponseAppearance::Suggested);
        let (me, id, o) = (self.clone(), id.to_string(), over.clone());
        ask.connect_response(None, move |_, r| {
            if r == "new" || r == "in" {
                let (me2, id) = (me.clone(), id.clone());
                account::account(&me.server).sign_in_over(&o, r == "new", move || me2.press(&id));
            }
        });
        ask.present(Some(&over));
    }

    fn press(self: &Rc<Self>, id: &str) {
        match account::session(&self.server) {
            Some(s) => drop(glib::spawn_future_local(self.clone().send(s, id.into()))),
            None => self.ask_who(id),
        }
    }

    /// Asks on which computer of the reader the app has to come.
    async fn send(self: Rc<Self>, session: Session, id: String) {
        let name = self.name(&id);
        let mut computers: Vec<_> = match session.shelves().await {
            Ok(all) => all.into_iter().filter(|s| !s.device.browser).collect(),
            Err(e) => {
                // signed out from elsewhere: the Account page has to know too
                account::account(&self.server).refresh();
                return self.say(&e.to_string());
            }
        };
        let Some(over) = self.say.borrow().clone() else { return };
        if computers.is_empty() {
            let ask = self.question(&id, "No Computer Yet", "On your computer with SplashOS, open Settings, then Accounts, and sign in with the same account. After that you can choose it here.");
            ask.set_response_label("cancel", "Close");
            ask.present(Some(&over));
            return;
        }
        // the one that is on is most likely the one
        computers.sort_by_key(|c| -c.device.seen);
        let list = gtk::ListBox::builder().selection_mode(gtk::SelectionMode::None).css_classes(["boxed-list"]).build();
        let ask = self.question(&id, &format!("Install {name}"), "On which computer? One that is off gets it when somebody logs in there.");
        for c in computers {
            let there = c.has(&id);
            let about = match &there {
                There::Installed => "Installed".into(),
                There::Waiting(_) => "Waiting to be installed".into(),
                There::Failed => "Could not be installed. Try again?".into(),
                There::No => ago(c.device.seen),
            };
            let free = matches!(there, There::No | There::Failed);
            let row = adw::ActionRow::builder().title(&c.device.name).subtitle(about).use_markup(false).activatable(free).build();
            row.add_prefix(&gtk::Image::from_icon_name("computer-symbolic"));
            match there {
                There::Installed => row.add_suffix(&gtk::Image::from_icon_name("object-select-symbolic")),
                There::Waiting(sent) => {
                    let off = gtk::Button::builder().icon_name("window-close-symbolic").tooltip_text("Do Not Install").valign(gtk::Align::Center).css_classes(["flat"]).build();
                    let (me, session, name, ask, on) = (self.clone(), session.clone(), name.clone(), ask.downgrade(), c.device.name.clone());
                    off.connect_clicked(move |_| {
                        if let Some(d) = ask.upgrade() {
                            d.close();
                        }
                        let (me, session, sent, name, on) = (me.clone(), session.clone(), sent.clone(), name.clone(), on.clone());
                        glib::spawn_future_local(async move {
                            match session.received(&sent).await {
                                Ok(()) => me.say(&format!("{name} will not be installed on {on}")),
                                Err(e) => me.say(&e.to_string()),
                            }
                        });
                    });
                    row.add_suffix(&off);
                }
                _ => row.add_suffix(&gtk::Image::from_icon_name("go-next-symbolic")),
            }
            let (me, session, id, name, ask) = (self.clone(), session.clone(), id.clone(), name.clone(), ask.downgrade());
            row.connect_activated(move |_| {
                if let Some(d) = ask.upgrade() {
                    d.close();
                }
                glib::spawn_future_local(me.clone().install(session.clone(), id.clone(), name.clone(), c.device.clone()));
            });
            list.append(&row);
        }
        ask.set_extra_child(Some(&list));
        ask.present(Some(&over));
    }

    /// Sends it, and says when it is there.
    async fn install(self: Rc<Self>, session: Session, id: String, name: String, to: Device) {
        if let Err(e) = session.send_app(&id, to.id, &account::browser()).await {
            return self.say(&e.to_string());
        }
        self.say(&format!("Installing {name} on {}", to.name));
        match session.arrives(&id, to.id, 30).await {
            Ok(Some(true)) => self.say(&format!("{name} is installed on {}", to.name)),
            Ok(Some(false)) => self.say(&format!("{name} could not be installed on {}", to.name)),
            // it is off, or somebody changed their mind
            _ => {}
        }
    }
}

impl std::ops::Deref for Web {
    type Target = Shelves;
    fn deref(&self) -> &Shelves {
        &self.shelves
    }
}

/// The Store with what a page can do. A new type, for `again` needs the `Rc`.
struct Counter(Rc<Web>);

impl Shop for Counter {
    fn shelves(&self) -> &Shelves {
        &self.0.shelves
    }
    fn state(&self, _: &str) -> State {
        State::Get
    }
    fn press(&self, id: &str) {
        self.0.press(id);
    }
    fn open(&self, id: &str) {
        self.0.open(id);
    }
    fn again(&self) {
        glib::spawn_future_local(self.0.clone().load());
    }
    fn here(&self, _: &str) -> Option<Here> {
        None
    }
    fn remove(&self, _: &str, _: &gtk::Widget) {}
    fn has_addon(&self, _: &str) -> bool {
        false
    }
    fn addon(&self, _: &Addon, _: bool) {}
    fn about(&self, a: &Arc<App>) -> Later<Option<About>> {
        let (base, id) = (self.0.base.clone(), a.id.clone());
        Box::pin(async move { About::web(&base, &id).await })
    }
    fn play(&self, _: &Video) -> Option<(gtk::Widget, Rc<dyn Play>)> {
        None
    }
    fn command(&self, a: &App) -> (String, String) {
        ("Used in a Terminal".into(), a.commands.first().cloned().unwrap_or_default())
    }
    fn reviews(&self) -> Option<String> {
        Some(format!("{}/reviews/", self.0.base))
    }
    fn is_computer(&self) -> bool {
        false
    }
}

struct Page {
    browse: Rc<Browse>,
    /// it goes where the address says, which is no news to the address
    led: Cell<bool>,
}

thread_local! {
    static PAGE: RefCell<Option<Rc<Page>>> = const { RefCell::new(None) };
}

fn address(p: Place) -> String {
    match p {
        Place::Search => "search".into(),
        Place::Category(i) => format!("in/{}", CATEGORIES[i].key),
        _ => String::new(),
    }
}

impl Page {
    fn moved(&self) {
        if self.led.get() {
            return;
        }
        let Some(p) = self.browse.nav.visible_page() else { return };
        // stories and lists have no address: they are at that of their place
        let place = p.tag().filter(|t| t.contains('.') && !t.contains(' ')).map_or_else(|| address(self.browse.place.get()), |t| t.to_string());
        let (place, title) = (CString::new(place).unwrap_or_default(), CString::new(p.title().as_str()).unwrap_or_default());
        unsafe { site_store_moved(place.as_ptr(), title.as_ptr()) }
    }

    fn show(&self, to: &str) {
        self.led.set(true);
        let b = &self.browse;
        let category = to.strip_prefix("in/").and_then(|k| CATEGORIES.iter().position(|c| c.key == k));
        match (to, category) {
            ("search", _) => b.go(Place::Search),
            (_, Some(i)) => b.go(Place::Category(i)),
            _ if to.contains('.') => {
                // back to an app that something was opened over
                // (find_page also finds a page that is still sliding away)
                let below = b.nav.navigation_stack().iter::<adw::NavigationPage>().flatten().find(|p| p.tag().is_some_and(|t| t == to));
                match below {
                    Some(p) => drop(b.nav.pop_to_page(&p)),
                    None => b.open_app(to),
                }
            }
            _ => b.go(Place::Discover),
        }
        self.led.set(false);
        self.moved();
    }
}

/// The Store, with what the server at `base` has.
/// # Safety
/// `base` is a string.
#[no_mangle]
pub unsafe extern "C" fn site_store_new(base: *const c_char) -> *mut gtk::ffi::GtkWidget {
    gtk::init().expect("the site has started GTK");
    let base = CStr::from_ptr(base).to_string_lossy().trim_end_matches('/').to_string();
    splash_ui::style(splash_store_ui::STYLE);

    let web = Rc::new(Web { shelves: Shelves::new(vec!["en".into()]), base: format!("{base}/store"), server: base, asking: Cell::new(false), say: RefCell::default(), said: RefCell::default() });
    let shop: Rc<dyn Shop> = Rc::new(Counter(web.clone()));
    let browse = Browse::new(&shop, Around { own: Vec::new(), heading: "", page: Box::new(|_, _| adw::Bin::new().upcast()), menu: None });
    web.say.replace(Some(browse.toasts.clone()));
    let narrow = adw::Breakpoint::new(adw::BreakpointCondition::parse("max-width: 700sp").expect("a condition"));
    browse.fold_at(&narrow);
    // of its own: only one of those of the window applies at a time
    let widget = adw::BreakpointBin::builder().width_request(300).height_request(200).child(&browse.split).build();
    widget.add_breakpoint(narrow);

    let page = Rc::new(Page { browse, led: Cell::new(false) });
    let me = Rc::downgrade(&page);
    page.browse.nav.connect_visible_page_notify(move |_| if let Some(p) = me.upgrade() { p.moved() });
    // another place with nothing open over it
    let me = Rc::downgrade(&page);
    if let Some(root) = page.browse.nav.visible_page() {
        root.connect_title_notify(move |_| if let Some(p) = me.upgrade() { p.moved() });
    }
    PAGE.set(Some(page));
    glib::spawn_future_local(web.load());
    widget.upcast::<gtk::Widget>().to_glib_full()
}

/// Goes to an address; "" is the front page. Null: stays where it was, and
/// says where that is.
/// # Safety
/// `to` is a string or null.
#[no_mangle]
pub unsafe extern "C" fn site_store_show(to: *const c_char) {
    let Some(p) = PAGE.with_borrow(|p| p.clone()) else { return };
    if to.is_null() {
        p.moved();
    } else {
        p.show(&CStr::from_ptr(to).to_string_lossy());
    }
}
