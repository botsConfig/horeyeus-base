// Tests for the reading list written by several windows.
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().

static const horeyeus::ReadingItem* f04_item(const horeyeus::ReadingList& list, const std::string& url) {
    for (const auto& i : list.items()) if (i.url == url) return &i;
    return nullptr;
}

// The list as a newly opened window sees it.
static horeyeus::ReadingList f04_open(const std::filesystem::path& dir) {
    horeyeus::ReadingList list;
    list.init(dir.string());
    return list;
}

static bool f04_has_tmp(const std::filesystem::path& dir) {
    for (const auto& e : std::filesystem::directory_iterator(dir))
        if (e.path().filename().string().find(".tmp") != std::string::npos) return true;
    return false;
}

static int run_f04_tests() {
    using namespace horeyeus;
    namespace fs = std::filesystem;
    using Add = ReadingList::AddResult;
    const std::string a = "https://a.org/", b = "https://b.org/", c = "https://c.org/", d = "https://d.org/";
    const fs::path dir = test_tmp_path("f04_reading");
    std::error_code ec;
    auto fresh = [&]() { fs::remove_all(dir, ec); fs::create_directories(dir, ec); };

    // Both windows add, in either order: both pages stay, newest first, in front of the older ones.
    for (const bool newer_last : {true, false}) {
        fresh();
        { ReadingList seed = f04_open(dir); seed.add(c, "C", 50); seed.add(d, "D", 60); }
        ReadingList wa = f04_open(dir), wb = f04_open(dir);
        CHECK(wa.add(a, "A", newer_last ? 100 : 101) == Add::Added && wb.add(b, "B", newer_last ? 101 : 100) == Add::Added,
              "f04: both windows add");
        const ReadingList now = f04_open(dir);
        const std::string first = newer_last ? b : a, second = newer_last ? a : b;
        CHECK(now.items().size() == 4 && now.items()[0].url == first && now.items()[1].url == second &&
                  now.items()[2].url == d && now.items()[3].url == c,
              "f04: two adds keep both, newest first");
        CHECK(wb.items().size() == 4 && wb.items()[0].url == first, "f04: the saving window shows the combined list");
    }

    // A removal elsewhere stays when this window saves something else, in both directions.
    fresh();
    { ReadingList seed = f04_open(dir); seed.add(a, "A", 100); seed.add(b, "B", 101); seed.add(c, "C", 102); }
    {
        ReadingList wa = f04_open(dir), wb = f04_open(dir);
        CHECK(wa.remove(a) && wb.set_read(b, true), "f04: remove here, mark there");
        ReadingList now = f04_open(dir);
        CHECK(now.items().size() == 2 && !now.contains(a) && f04_item(now, b)->read, "f04: a removed page stays removed");
        CHECK(!wb.contains(a), "f04: the other window drops it too");
        // Removed here although its read mark changed there.
        ReadingList wc = f04_open(dir), wd = f04_open(dir);
        CHECK(wc.toggle_read(c) && wd.remove(c) && !f04_open(dir).contains(c), "f04: removal wins over a read mark");
        CHECK(wc.toggle_read(b) && !wc.contains(c) && !f04_open(dir).contains(c), "f04: and it is not restored later");
    }

    // A read mark survives another window adding; toggle flips what the window shows.
    fresh();
    { ReadingList seed = f04_open(dir); seed.add(a, "A", 100); }
    {
        ReadingList wa = f04_open(dir), wb = f04_open(dir);
        CHECK(wa.set_read(a, true) && wb.add(b, "B", 101) == Add::Added, "f04: mark here, add there");
        CHECK(f04_item(f04_open(dir), a)->read && f04_item(wb, a)->read, "f04: the read mark survives");
        ReadingList wc = f04_open(dir), wd = f04_open(dir);
        CHECK(wc.toggle_read(a) && !f04_item(wc, a)->read, "f04: toggle in one window");
        CHECK(f04_item(wd, a)->read && wd.toggle_read(a) && !f04_item(wd, a)->read && !f04_item(f04_open(dir), a)->read,
              "f04: toggle flips what this window shows, not twice");
    }

    // Word counts and offline copies set in one window survive the other window's saves.
    fresh();
    { ReadingList seed = f04_open(dir); seed.add(a, "A", 100); seed.add(b, "B", 101); }
    {
        ReadingList wa = f04_open(dir), wb = f04_open(dir), wc = f04_open(dir);
        CHECK(wa.set_words(a, 460) && wa.set_offline_path(a, "/copies/a.mhtml"), "f04: words and copy set");
        CHECK(wb.set_read(b, true) && wb.words_of(a) == 460 && wb.offline_path_of(a) == "/copies/a.mhtml", "f04: the other window keeps them");
        const ReadingList now = f04_open(dir);
        CHECK(now.words_of(a) == 460 && now.offline_path_of(a) == "/copies/a.mhtml", "f04: and they stay in the files");
        std::string gone;
        CHECK(wc.offline_path_of(a).empty() && wc.remove(a, gone) && gone == "/copies/a.mhtml",
              "f04: remove reports a copy only the file knows");
        CHECK(!fs::exists(dir / "reading_words.tsv") && !fs::exists(dir / "reading_offline.tsv"), "f04: empty side lists have no file");
    }

    // Late results for a page removed elsewhere do not bring it back.
    fresh();
    { ReadingList seed = f04_open(dir); seed.add(a, "A", 100); seed.add(b, "B", 101); seed.add(c, "C", 102); seed.set_offline_path(c, "/copies/c.mhtml"); }
    {
        ReadingList w1 = f04_open(dir), w2 = f04_open(dir), w3 = f04_open(dir), wa = f04_open(dir);
        CHECK(wa.remove(a) && wa.remove(b) && wa.remove(c), "f04: removed in one window");
        CHECK(!w1.set_words(a, 100) && !w1.contains(a), "f04: late word count");
        CHECK(!w2.set_offline_path(b, "/copies/b.mhtml") && !w2.contains(b), "f04: late offline copy");
        CHECK(!w3.set_offline_path(c, "/copies/c.mhtml"), "f04: late copy at the same path");
        CHECK(f04_open(dir).items().empty() && !fs::exists(dir / "reading_words.tsv") && !fs::exists(dir / "reading_offline.tsv"),
              "f04: nothing comes back");
    }

    // The same page added in both windows appears once.
    fresh();
    {
        ReadingList wa = f04_open(dir), wb = f04_open(dir);
        CHECK(wa.add(a, "A title", 100) == Add::Added && wb.add(a, "B title", 101) == Add::Added, "f04: same page twice");
        const ReadingList now = f04_open(dir);
        CHECK(now.items().size() == 1 && now.items()[0].title == "A title" && now.items()[0].added == 100 && wb.items().size() == 1,
              "f04: appears once, as first saved");
    }

    // A failed write keeps this window's changes for the next save; added in both, its words and copy fill the gaps.
    fresh();
    {
        const fs::path block = dir / "reading_list.tsv.tmp";
        fs::create_directories(block / "x", ec);
        ReadingList wb = f04_open(dir);
        CHECK(wb.add(a, "A", 100) == Add::Added && wb.set_words(a, 230) && wb.set_offline_path(a, "/copies/a.mhtml"),
              "f04: kept in memory when the list cannot be written");
        CHECK(!fs::exists(dir / "reading_list.tsv") && !fs::exists(dir / "reading_words.tsv"), "f04: nothing written");
        fs::remove_all(block, ec);
        ReadingList wa = f04_open(dir);
        wa.add(a, "A", 90);
        CHECK(wb.add(b, "B", 101) == Add::Added, "f04: next save");
        const ReadingList now = f04_open(dir);
        CHECK(now.items().size() == 2 && now.words_of(a) == 230 && now.offline_path_of(a) == "/copies/a.mhtml" &&
                  f04_item(now, a)->added == 90,
              "f04: the pending changes reach the file");
    }

    // A list that cannot be read is left alone; a missing one is written again.
    fresh();
    {
        ReadingList w = f04_open(dir);
        w.add(a, "A", 100);
        fs::remove(dir / "reading_list.tsv", ec);
        CHECK(w.set_read(a, true) && f04_open(dir).contains(a), "f04: a missing list is written from memory");
        fs::remove(dir / "reading_list.tsv", ec);
        fs::create_directories(dir / "reading_list.tsv", ec);
        CHECK(w.set_words(a, 500) && w.words_of(a) == 500 && fs::is_directory(dir / "reading_list.tsv") &&
                  !fs::exists(dir / "reading_words.tsv"),
              "f04: an unreadable list writes nothing");
    }

    // A full list: two windows may go one over; add() still drops only one read item.
    fresh();
    {
        {
            std::ofstream out(dir / "reading_list.tsv");
            for (size_t i = 0; i + 1 < ReadingList::kMaxItems; ++i)
                out << "https://full.org/" << i << "\tt\t" << (1000 - i) << '\t' << (i + 3 >= ReadingList::kMaxItems ? 1 : 0) << '\n';
        }
        ReadingList wa = f04_open(dir), wb = f04_open(dir);
        CHECK(wa.add(a, "A", 2000) == Add::Added && wb.add(b, "B", 2001) == Add::Added, "f04: both fill the last place");
        ReadingList w = f04_open(dir);
        CHECK(w.items().size() == ReadingList::kMaxItems + 1 && w.contains(a) && w.contains(b), "f04: nothing dropped over the limit");
        CHECK(w.add(c, "C", 2002) == Add::Added && w.items().size() == ReadingList::kMaxItems + 1 &&
                  f04_open(dir).items().size() == ReadingList::kMaxItems + 1,
              "f04: add drops one read item");
    }

    // A damaged line costs that entry only.
    fresh();
    {
        ReadingList w = f04_open(dir);
        w.add(a, "A", 100);
        { std::ofstream out(dir / "reading_list.tsv", std::ios::app); out << "damaged line\nhttps://e.org/\tE\tnotatime\t0\n" << b << "\tB\t101\t0\n"; }
        CHECK(w.set_read(a, true) && w.items().size() == 2 && w.items()[0].url == b && w.items()[1].read, "f04: damaged lines are skipped");
    }

    CHECK(!f04_has_tmp(dir), "f04: no temporary file left");
#if !defined(_WIN32)
    {
        ReadingList w = f04_open(dir);
        w.set_words(a, 10);
        w.set_offline_path(a, "/copies/a.mhtml");
        for (const fs::path& f : {w.file_path(), w.words_path(), w.offline_list_path()})
            CHECK(fs::status(f).permissions() == (fs::perms::owner_read | fs::perms::owner_write), "f04: owner-only files");
    }
#endif
    fs::remove_all(dir, ec);
    return 0;
}
