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
    /// https://…/store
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
        self.open(id);
    }
    fn open(&self, id: &str) {
        splash_net::open(&format!("appstream:{id}"), None);
        let toast = adw::Toast::new("On SplashOS this opens in the Store");
        if let Some(last) = self.0.said.replace(Some(toast.clone())) {
            last.dismiss();
        }
        if let Some(t) = &*self.0.say.borrow() {
            t.add_toast(toast);
        }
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

    let web = Rc::new(Web { shelves: Shelves::new(vec!["en".into()]), base: format!("{base}/store"), asking: Cell::new(false), say: RefCell::default(), said: RefCell::default() });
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
