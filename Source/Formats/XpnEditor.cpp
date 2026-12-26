#include "XpnEditor.h"
#include "Library.h"
#include "../Model/UserFiles.h"
#include <map>
#include <set>

namespace kaia
{

namespace
{
    constexpr juce::uint32 kSigLocal     = 0x04034b50;
    constexpr juce::uint32 kSigEOCD      = 0x06054b50;
    constexpr juce::uint32 kSigZip64EOCD = 0x06064b50;
    constexpr juce::uint32 kSigZip64Loc  = 0x07064b50;

    juce::uint16 rd16 (const juce::uint8* p) { return (juce::uint16) (p[0] | (p[1] << 8)); }
    juce::uint32 rd32 (const juce::uint8* p) { return (juce::uint32) p[0] | ((juce::uint32) p[1] << 8) | ((juce::uint32) p[2] << 16) | ((juce::uint32) p[3] << 24); }

    void wr32 (juce::uint8* p, juce::uint32 v)
    {
        for (int i = 0; i < 4; ++i)
            p[i] = (juce::uint8) (v >> (8 * i));
    }

    void wr64 (juce::uint8* p, juce::uint64 v)
    {
        for (int i = 0; i < 8; ++i)
            p[i] = (juce::uint8) (v >> (8 * i));
    }

    bool isJunk (const juce::String& path)
    {
        return path.startsWith ("__MACOSX/") || path.fromLastOccurrenceOf ("/", false, false).startsWith ("._");
    }

    // A program's name as previews use it: "Kit" for "Programs/Kit.xpm" and "[Previews]/Kit.xpm.wav"
    juce::String programName (const juce::String& path)
    {
        auto name = LibraryPack::displayName (path);
        if (isProgramFileName (name))
            name = name.upToLastOccurrenceOf (".", false, false);
        return name.toLowerCase();
    }

    // Points the central directory record at its entry's new local header (never further on
    // than before: entries keep their order and only ones before it are removed)
    bool patchLocalOffset (juce::MemoryBlock& record, juce::uint64 newOffset)
    {
        auto* h = static_cast<juce::uint8*> (record.getData());
        if (rd32 (h + 42) != 0xFFFFFFFF)
        {
            jassert (newOffset < 0xFFFFFFFF);
            wr32 (h + 42, (juce::uint32) newOffset);
            return true;
        }

        // Zip64: the offset is in the extended information, after the sizes that overflowed
        auto nameLen = rd16 (h + 28), extraLen = rd16 (h + 30);
        if (46u + nameLen + extraLen > record.getSize())
            return false;
        auto* extra = h + 46 + nameLen;
        size_t ep = 0;
        while (ep + 4 <= extraLen)
        {
            auto id = rd16 (extra + ep), sz = rd16 (extra + ep + 2);
            if (ep + 4 + sz > extraLen)
                break;
            if (id == 0x0001)
            {
                size_t dp = 0;
                if (rd32 (h + 24) == 0xFFFFFFFF) dp += 8;
                if (rd32 (h + 20) == 0xFFFFFFFF) dp += 8;
                if (dp + 8 > sz)
                    return false;
                wr64 (extra + ep + 4 + dp, newOffset);
                return true;
            }
            ep += 4 + (size_t) sz;
        }
        return false;
    }

    bool copyBytes (juce::FileInputStream& in, juce::FileOutputStream& out, juce::int64 start, juce::int64 length,
                    juce::HeapBlock<char>& buffer, int bufferSize, const std::function<void (juce::int64)>& advanced)
    {
        if (! in.setPosition (start))
            return false;
        while (length > 0)
        {
            auto chunk = (int) juce::jmin<juce::int64> (length, bufferSize);
            if (in.read (buffer.get(), chunk) != chunk || ! out.write (buffer.get(), (size_t) chunk))
                return false;
            length -= chunk;
            advanced (chunk);
        }
        return true;
    }

    // The rewritten archive must list exactly the kept entries, each with its local header in place
    bool verify (const juce::File& file, const juce::StringArray& expectedNames)
    {
        ZipReader check (file);
        if (! check.isValid() || (int) check.getEntries().size() != expectedNames.size())
            return false;
        juce::FileInputStream in (file);
        if (! in.openedOk())
            return false;
        for (size_t i = 0; i < check.getEntries().size(); ++i)
        {
            auto& e = check.getEntries()[i];
            if (e.name != expectedNames[(int) i])
                return false;
            juce::uint8 lh[30];
            if (! in.setPosition ((juce::int64) e.localHeaderOffset) || in.read (lh, 30) != 30 || rd32 (lh) != kSigLocal)
                return false;
        }
        return true;
    }
}

//==============================================================================
juce::String XpnEditor::describeSize (juce::uint64 bytes)
{
    if (bytes < 1024 * 1024)
        return juce::String (juce::jmax<juce::uint64> (1, (bytes + 1023) / 1024)) + " KB";
    if (bytes < (juce::uint64) 1024 * 1024 * 1024)
        return juce::String ((double) bytes / (1024.0 * 1024.0), 1) + " MB";
    return juce::String ((double) bytes / (1024.0 * 1024.0 * 1024.0), 2) + " GB";
}

XpnEditor::Plan XpnEditor::makePlan (const juce::File& xpn, const juce::StringArray& programEntries)
{
    Plan plan;
    plan.archive = xpn;

    ZipReader zip (xpn);
    if (! zip.isValid())
    {
        plan.error = zip.getError();
        return plan;
    }
    if (zip.hasEncryptedEntries())
    {
        plan.error = xpn.getFileName() + " is copy-protected: Kaia doesn't change it.";
        return plan;
    }

    std::set<juce::String> deleting;
    for (auto& p : programEntries)
    {
        if (zip.indexOf (p, false) < 0)
        {
            plan.error = p + " is no longer in " + xpn.getFileName() + ". Rescan the library and try again.";
            return plan;
        }
        if (deleting.insert (p).second)
            plan.programs.add (p);
    }
    if (plan.programs.isEmpty())
    {
        plan.error = "No programs chosen.";
        return plan;
    }

    juce::StringArray unreadable;
    juce::String error;
    auto used = KitLoader::samplesOfArchivePrograms (xpn, unreadable, error);
    if (error.isNotEmpty())
    {
        plan.error = error;
        return plan;
    }

    std::set<juce::String> keptUse, deletedUse, keptNames, deletedNames;
    for (auto& [program, samples] : used)
    {
        bool del = deleting.count (program) > 0;
        (del ? deletedUse : keptUse).insert (samples.begin(), samples.end());
    }
    for (auto& e : zip.getEntries())
        if (! e.isDirectory() && ! isJunk (e.name) && isProgramFileName (e.name))
            (deleting.count (e.name) > 0 ? deletedNames : keptNames).insert (programName (e.name));
    for (auto& u : unreadable)
        if (deleting.count (u) == 0)
            plan.unreadable.add (u);

    plan.programFiles = plan.programs;
    std::set<juce::String> taken (deleting);

    // Preview renders ("[Previews]/Kit.xpm.wav") go with their program, unless another program
    // has the same name or plays the file
    for (auto& e : zip.getEntries())
    {
        if (e.isDirectory() || isJunk (e.name) || ! isAudioFileName (e.name)
            || ! LibraryPack::folderOf (e.name).containsIgnoreCase ("previews"))
            continue;
        auto name = programName (e.name);
        if (deletedNames.count (name) > 0 && keptNames.count (name) == 0 && keptUse.count (e.name) == 0)
        {
            plan.programFiles.add (e.name);
            taken.insert (e.name);
        }
    }

    for (auto& s : deletedUse)
    {
        if (keptUse.count (s) > 0 || taken.count (s) > 0)
            continue;
        auto idx = zip.indexOf (s, false);
        if (idx < 0)
            continue;
        plan.orphanSamples.add (s);
        plan.orphanBytes += zip.getEntries()[(size_t) idx].compressedSize;
    }
    plan.orphanSamples.sortNatural();
    return plan;
}

bool XpnEditor::apply (const Plan& plan, bool withOrphans, juce::String& error, const std::function<void (float)>& progress)
{
    if (plan.error.isNotEmpty())
    {
        error = plan.error;
        return false;
    }

    ZipReader zip (plan.archive);
    if (! zip.isValid())
    {
        error = zip.getError();
        return false;
    }

    std::set<juce::String> all;
    for (auto& e : zip.getEntries())
        all.insert (e.name);

    juce::StringArray remove (plan.programFiles);
    if (withOrphans && plan.canDeleteOrphans())
        remove.addArray (plan.orphanSamples);

    // macOS copies leave "._<name>" companions (in "__MACOSX/" or next to the file)
    for (int i = 0, n = remove.size(); i < n; ++i)
    {
        auto folder = LibraryPack::folderOf (remove[i]);
        auto base = remove[i].fromLastOccurrenceOf ("/", false, false);
        auto prefix = folder.isEmpty() ? juce::String() : folder + "/";
        for (auto& companion : { "__MACOSX/" + prefix + "._" + base, prefix + "._" + base })
            if (all.count (companion) > 0)
                remove.addIfNotAlreadyThere (companion);
    }

    // Folders left empty by this (a program's "_[ProgramData]/", say) go too
    std::set<juce::String> removing (remove.begin(), remove.end());
    for (auto& d : zip.getEntries())
    {
        if (! d.isDirectory())
            continue;
        int before = 0, after = 0;
        for (auto& e : zip.getEntries())
        {
            if (e.isDirectory() || ! e.name.startsWith (d.name))
                continue;
            ++before;
            if (removing.count (e.name) == 0)
                ++after;
        }
        if (before > 0 && after == 0)
            remove.add (d.name);
    }

    if (! removeEntries (plan.archive, remove, error, progress))
        return false;

    // Favourites of what's gone
    auto favourites = Favourites::load();
    auto pack = plan.archive.getFullPathName();
    bool changed = false;
    for (auto& r : remove)
        for (auto* kind : { "program", "sample" })
            changed = favourites.erase (juce::String (kind) + "\t" + pack + "\t" + r) > 0 || changed;
    if (changed)
        Favourites::save (favourites);
    return true;
}

bool XpnEditor::removeEntries (const juce::File& file, const juce::StringArray& names, juce::String& error,
                               const std::function<void (float)>& progress)
{
    // Through a symbolic link: rewrite the expansion it points to and leave the link alone
    auto xpn = file;
    for (int i = 0; i < 16 && xpn.isSymbolicLink(); ++i)
        xpn = xpn.getLinkedTarget();

    ZipReader zip (xpn);      // not the shared reader: this one must match the file as it is now
    if (! zip.isValid())
    {
        error = zip.getError();
        return false;
    }

    auto& entries = zip.getEntries();
    std::set<juce::String> removing (names.begin(), names.end());
    std::vector<size_t> kept;
    for (size_t i = 0; i < entries.size(); ++i)
        if (removing.count (entries[i].name) == 0)
            kept.push_back (i);
    if (kept.size() == entries.size())
        return true;
    if (kept.empty())
    {
        error = "That would leave " + xpn.getFileName() + " empty.";
        return false;
    }

    // Each entry's data runs from its local header to the next entry's (data descriptors included)
    auto cdStart = zip.getCentralDirectoryOffset();
    std::vector<size_t> byPosition (entries.size());
    for (size_t i = 0; i < byPosition.size(); ++i)
        byPosition[i] = i;
    std::sort (byPosition.begin(), byPosition.end(), [&] (size_t a, size_t b) { return entries[a].localHeaderOffset < entries[b].localHeaderOffset; });
    std::vector<juce::uint64> regionEnd (entries.size());
    for (size_t k = 0; k < byPosition.size(); ++k)
    {
        auto start = entries[byPosition[k]].localHeaderOffset;
        auto end = k + 1 < byPosition.size() ? entries[byPosition[k + 1]].localHeaderOffset : cdStart;
        if (end <= start || end > cdStart)
        {
            error = xpn.getFileName() + " has an unusual layout: Kaia won't rewrite it.";
            return false;
        }
        regionEnd[byPosition[k]] = end;
    }

    std::set<size_t> keptSet (kept.begin(), kept.end());
    juce::int64 toCopy = 0;
    for (auto i : kept)
        toCopy += (juce::int64) (regionEnd[i] - entries[i].localHeaderOffset);

    auto dir = xpn.getParentDirectory();
    if (! dir.hasWriteAccess())
    {
        error = "Kaia may not write in " + dir.getFullPathName() + ".";
        return false;
    }
    if (dir.getBytesFreeOnVolume() < toCopy + (juce::int64) (1 << 20))
    {
        error = "Not enough free disk space: rewriting " + xpn.getFileName() + " needs "
                + describeSize ((juce::uint64) toCopy) + " next to it.";
        return false;
    }

    auto temp = xpn.getSiblingFile (xpn.getFileName() + ".kaia-tmp");
    temp.deleteFile();
    juce::StringArray keptNames;
    bool ok = false;
    {
        juce::FileInputStream in (xpn);
        juce::FileOutputStream out (temp);
        if (! in.openedOk() || ! out.openedOk())
        {
            error = "Could not open " + (in.openedOk() ? temp : xpn).getFullPathName();
            temp.deleteFile();
            return false;
        }

        constexpr int kBufferSize = 1 << 20;
        juce::HeapBlock<char> buffer (kBufferSize);
        juce::int64 copied = 0;
        auto advanced = [&] (juce::int64 n)
        {
            copied += n;
            if (progress)
                progress (toCopy > 0 ? (float) ((double) copied / (double) toCopy) : 1.0f);
        };

        ok = true;
        std::map<size_t, juce::uint64> newOffset;
        for (auto i : byPosition)
        {
            if (keptSet.count (i) == 0)
                continue;
            newOffset[i] = (juce::uint64) out.getPosition();
            auto start = (juce::int64) entries[i].localHeaderOffset;
            if (! copyBytes (in, out, start, (juce::int64) regionEnd[i] - start, buffer, kBufferSize, advanced))
            {
                ok = false;
                break;
            }
        }

        auto newCdStart = (juce::uint64) out.getPosition();
        for (size_t k = 0; ok && k < kept.size(); ++k)
        {
            auto& e = entries[kept[k]];
            juce::MemoryBlock record ((size_t) e.centralLength);
            ok = in.setPosition ((juce::int64) e.centralOffset)
                 && in.read (record.getData(), e.centralLength) == e.centralLength
                 && patchLocalOffset (record, newOffset[kept[k]])
                 && out.write (record.getData(), record.getSize());
            keptNames.add (e.name);
        }

        if (ok)
        {
            auto count = (juce::uint64) kept.size();
            auto cdSize = (juce::uint64) out.getPosition() - newCdStart;
            bool zip64 = count >= 0xFFFF || cdSize >= 0xFFFFFFFF || newCdStart >= 0xFFFFFFFF;
            if (zip64)
            {
                auto z64Pos = (juce::uint64) out.getPosition();
                out.writeInt ((int) kSigZip64EOCD);
                out.writeInt64 (44);
                out.writeShort (45);
                out.writeShort (45);
                out.writeInt (0);
                out.writeInt (0);
                out.writeInt64 ((juce::int64) count);
                out.writeInt64 ((juce::int64) count);
                out.writeInt64 ((juce::int64) cdSize);
                out.writeInt64 ((juce::int64) newCdStart);
                out.writeInt ((int) kSigZip64Loc);
                out.writeInt (0);
                out.writeInt64 ((juce::int64) z64Pos);
                out.writeInt (1);
            }
            auto& comment = zip.getComment();
            out.writeInt ((int) kSigEOCD);
            out.writeShort (0);
            out.writeShort (0);
            out.writeShort ((short) juce::jmin<juce::uint64> (count, 0xFFFF));
            out.writeShort ((short) juce::jmin<juce::uint64> (count, 0xFFFF));
            out.writeInt ((int) juce::jmin<juce::uint64> (cdSize, 0xFFFFFFFF));
            out.writeInt ((int) juce::jmin<juce::uint64> (newCdStart, 0xFFFFFFFF));
            out.writeShort ((short) comment.getSize());
            if (comment.getSize() > 0)
                out.write (comment.getData(), comment.getSize());
            out.flush();
            ok = out.getStatus().wasOk();
        }
    }

    if (! ok)
        error = "Could not write the new " + xpn.getFileName() + " (is the disk full?). The expansion wasn't changed.";
    else if (! verify (temp, keptNames))
    {
        ok = false;
        error = "The rewritten " + xpn.getFileName() + " didn't check out, so it wasn't used. The expansion wasn't changed.";
    }
    else if (! temp.replaceFileIn (xpn))
    {
        ok = false;
        error = "Could not replace " + xpn.getFullPathName() + ". The expansion wasn't changed.";
    }

    if (! ok)
        temp.deleteFile();
    return ok;
}

}
