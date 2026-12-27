#include "XpnEditor.h"
#include "Library.h"
#include "ProgramName.h"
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

    void wr16 (juce::uint8* p, juce::uint32 v)
    {
        p[0] = (juce::uint8) v;
        p[1] = (juce::uint8) (v >> 8);
    }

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

    juce::uint32 crc32 (const juce::MemoryBlock& data)
    {
        juce::uint32 crc = 0xFFFFFFFF;
        for (auto c : data)
        {
            crc ^= (juce::uint8) c;
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320u : 0u);
        }
        return ~crc;
    }

    // An entry's new content, deflated for the archive
    struct NewData
    {
        explicit NewData (const juce::MemoryBlock& content)
            : size ((juce::uint32) content.getSize()), crc (crc32 (content))
        {
            juce::MemoryOutputStream result (deflated, false);
            {
                juce::GZIPCompressorOutputStream z (result, 9, juce::GZIPCompressorOutputStream::windowBitsRaw);
                z.write (content.getData(), content.getSize());
            }
            result.flush();
        }

        juce::MemoryBlock deflated;
        juce::uint32 size, crc;
    };

    // What changes in a rewritten archive
    struct Changes
    {
        std::set<juce::String> remove;                        // entries left out
        std::map<juce::String, juce::String> rename;          // old path -> new path
        std::map<juce::String, juce::MemoryBlock> content;    // new contents, by the entry's old path
    };

    constexpr int kFlagDataDescriptor = 1 << 3, kFlagUtf8 = 1 << 11;

    // Flags, sizes and so on for an entry with new content, at `h` = the version-needed field, which
    // local and central headers lay out alike from there on
    void writeNewData (juce::uint8* h, const NewData& data)
    {
        wr16 (h, 20);
        wr16 (h + 2, rd16 (h + 2) & ~(juce::uint32) kFlagDataDescriptor);
        wr16 (h + 4, 8);
        wr32 (h + 10, data.crc);
        wr32 (h + 14, (juce::uint32) data.deflated.getSize());
        wr32 (h + 18, data.size);
    }

    void writeName (juce::uint8* h, const juce::String& name)
    {
        wr16 (h + 22, (juce::uint32) name.getNumBytesAsUTF8());
        if (name.getNumBytesAsUTF8() != (size_t) name.length())
            wr16 (h + 2, rd16 (h + 2) | (juce::uint32) kFlagUtf8);
    }

    // A central directory record made anew: another name or content, or an offset that no longer fits the
    // record's 32 bits
    juce::MemoryBlock rebuildRecord (const juce::MemoryBlock& record, const ZipReader::Entry& entry, juce::uint64 newOffset,
                                     const juce::String* newName, const NewData* data)
    {
        auto* old = static_cast<const juce::uint8*> (record.getData());
        size_t nameLen = rd16 (old + 28), extraLen = rd16 (old + 30), commentLen = rd16 (old + 32);

        juce::uint8 h[46];
        std::memcpy (h, old, 46);
        if (newName != nullptr)
            writeName (h + 6, *newName);
        if (data != nullptr)
            writeNewData (h + 6, *data);

        auto uncompressed = data != nullptr ? (juce::uint64) data->size : entry.uncompressedSize;
        auto compressed = data != nullptr ? (juce::uint64) data->deflated.getSize() : entry.compressedSize;
        juce::MemoryOutputStream zip64, extra;
        auto put = [&zip64] (juce::uint8* field, juce::uint64 value)
        {
            auto fits = value < 0xFFFFFFFF;
            wr32 (field, fits ? (juce::uint32) value : 0xFFFFFFFF);
            if (! fits)
                zip64.writeInt64 ((juce::int64) value);
        };
        put (h + 24, uncompressed);
        put (h + 20, compressed);
        put (h + 42, newOffset);
        wr16 (h + 34, 0);                                     // disk number: always this file
        if (zip64.getDataSize() > 0)
        {
            wr16 (h + 6, juce::jmax ((juce::uint32) 45, (juce::uint32) rd16 (h + 6)));
            extra.writeShort (0x0001);
            extra.writeShort ((short) zip64.getDataSize());
            extra << zip64;
        }
        // The other extra fields stay, except the old name's Unicode copy
        for (size_t at = 0; at + 4 <= extraLen;)
        {
            auto* field = old + 46 + nameLen + at;
            auto id = rd16 (field);
            size_t length = 4 + (size_t) rd16 (field + 2);
            if (at + length > extraLen)
                break;
            if (id != 0x0001 && ! (id == 0x7075 && newName != nullptr))
                extra.write (field, length);
            at += length;
        }
        wr16 (h + 30, (juce::uint32) extra.getDataSize());

        juce::MemoryBlock result (h, 46);
        if (newName != nullptr)
            result.append (newName->toRawUTF8(), newName->getNumBytesAsUTF8());
        else
            result.append (old + 46, nameLen);
        result.append (extra.getData(), extra.getDataSize());
        result.append (old + 46 + nameLen + extraLen, commentLen);
        return result;
    }

    // Points the central directory record at its entry's new local header. False when the record has no
    // room for it (rebuildRecord then).
    bool patchLocalOffset (juce::MemoryBlock& record, juce::uint64 newOffset)
    {
        auto* h = static_cast<juce::uint8*> (record.getData());
        if (rd32 (h + 42) != 0xFFFFFFFF)
        {
            if (newOffset >= 0xFFFFFFFF)
                return false;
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

    // The rewritten archive must list exactly the expected entries, each with its local header in place,
    // and new contents (by the entry's new name) must read back
    bool verify (const juce::File& file, const juce::StringArray& expectedNames,
                 const std::map<juce::String, juce::MemoryBlock>& expectedContent)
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
        for (auto& [name, content] : expectedContent)
        {
            juce::MemoryBlock data;
            juce::String error;
            if (! check.readEntry (check.indexOf (name, false), data, error) || data != content)
                return false;
        }
        return true;
    }

    bool rewriteArchive (const juce::File& file, const Changes& changes, juce::String& error,
                         const std::function<void (float)>& progress);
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
    Changes changes;
    changes.remove.insert (names.begin(), names.end());
    return rewriteArchive (file, changes, error, progress);
}

//==============================================================================
juce::String XpnEditor::nameProblem (const juce::String& name)
{
    if (name.trim().isEmpty())
        return "Type a name.";
    if (name.containsAnyOf ("/\\:*?\"<>|"))
        return "A name can't contain / \\ : * ? \" < > |";
    for (auto p = name.getCharPointer(); ! p.isEmpty();)
        if (p.getAndAdvance() < 32)
            return "A name can't contain control characters.";
    if (name.trim().startsWithChar ('.') || name.trim().endsWithChar ('.'))
        return "A name can't start or end with a dot.";
    if (name.trim().getNumBytesAsUTF8() > 200)
        return "That name is too long.";
    return {};
}

bool XpnEditor::renameProgram (const juce::File& xpn, const juce::String& programEntry, const juce::String& typedName,
                               juce::String& newEntry, juce::String& error, const std::function<void (float)>& progress)
{
    auto name = typedName.trim();
    error = nameProblem (name);
    if (error.isNotEmpty())
        return false;

    ZipReader zip (xpn);
    if (! zip.isValid())
    {
        error = zip.getError();
        return false;
    }
    if (zip.hasEncryptedEntries())
    {
        error = xpn.getFileName() + " is copy-protected: Kaia doesn't change it.";
        return false;
    }
    auto index = zip.indexOf (programEntry, false);
    if (index < 0 || ! isProgramFileName (programEntry))
    {
        error = programEntry + " is no longer in " + xpn.getFileName() + ". Rescan the library and try again.";
        return false;
    }

    auto oldName = LibraryPack::displayName (programEntry);
    auto folder = LibraryPack::folderOf (programEntry);
    auto prefix = folder.isEmpty() ? juce::String() : folder + "/";
    auto extension = programEntry.substring (prefix.length() + oldName.length());
    newEntry = prefix + name + extension;
    if (newEntry == programEntry)
        return true;

    // Another program with this file name (whatever its case: Windows and macOS don't tell them apart)
    std::set<juce::String> all;
    bool sameNameElsewhere = false, sameStemHere = false;
    for (auto& e : zip.getEntries())
    {
        all.insert (e.name);
        if (e.name == programEntry)
            continue;
        if (e.name.equalsIgnoreCase (newEntry))
        {
            error = "The expansion already has a program called \"" + LibraryPack::displayName (e.name) + "\""
                    + (folder.isEmpty() ? juce::String() : " in " + folder) + ".";
            return false;
        }
        if (! e.isDirectory() && ! isJunk (e.name) && isProgramFileName (e.name) && programName (e.name) == programName (programEntry))
        {
            sameNameElsewhere = true;
            sameStemHere = sameStemHere || LibraryPack::folderOf (e.name) == folder;
        }
    }

    Changes changes;
    changes.rename[programEntry] = newEntry;

    // Its preview render ("[Previews]/Kit.xpm.wav"), found by name: unless another program shares it
    if (! sameNameElsewhere)
        for (auto& e : zip.getEntries())
            if (! e.isDirectory() && ! isJunk (e.name) && isAudioFileName (e.name)
                && LibraryPack::folderOf (e.name).containsIgnoreCase ("previews") && programName (e.name) == programName (programEntry))
            {
                auto previewPrefix = LibraryPack::folderOf (e.name) + "/";
                auto renamed = previewPrefix + name + e.name.substring (previewPrefix.length() + oldName.length());
                if (all.count (renamed) == 0)
                    changes.rename[e.name] = renamed;
            }

    // Its samples, when it has a folder of its own next to it as MPC 3 saves them: found by name too
    auto dataFolder = prefix + oldName + "_[ProgramData]/", newDataFolder = prefix + name + "_[ProgramData]/";
    bool movesData = false;
    if (! sameStemHere)
        for (auto& e : zip.getEntries())
            if (e.name.startsWith (dataFolder))
            {
                changes.rename[e.name] = newDataFolder + e.name.substring (dataFolder.length());
                movesData = true;
            }
    if (movesData)
        for (auto& e : all)
            if (changes.rename.count (e) == 0 && e.startsWithIgnoreCase (newDataFolder))
            {
                error = "The expansion already has a folder called \"" + name + "_[ProgramData]\".";
                return false;
            }

    // macOS "._<name>" companions follow their files
    for (auto& [from, to] : std::map<juce::String, juce::String> (changes.rename))
    {
        auto companion = [] (const juce::String& path)
        {
            auto base = path.fromLastOccurrenceOf ("/", false, false);
            return path.dropLastCharacters (base.length()) + "._" + base;
        };
        for (auto* root : { "", "__MACOSX/" })
            if (all.count (root + companion (from)) > 0 && all.count (root + companion (to)) == 0)
                changes.rename[root + companion (from)] = root + companion (to);
    }

    // The name inside the program: Kaia and the MPC show it once it's loaded. A program Kaia can't read
    // is only renamed.
    juce::MemoryBlock program, renamedProgram;
    juce::String readError;
    if (zip.readEntry (index, program, readError)
        && withProgramName (program, extension.equalsIgnoreCase (".pgm"), oldName, name, movesData, renamedProgram))
        changes.content[programEntry] = renamedProgram;

    if (! rewriteArchive (xpn, changes, error, progress))
        return false;

    // Favourites follow
    auto favourites = Favourites::load();
    auto pack = xpn.getFullPathName();
    bool changed = false;
    for (auto& [from, to] : changes.rename)
        for (auto* kind : { "program", "sample" })
            if (favourites.erase (juce::String (kind) + "\t" + pack + "\t" + from) > 0)
            {
                favourites.insert (juce::String (kind) + "\t" + pack + "\t" + to);
                changed = true;
            }
    if (changed)
        Favourites::save (favourites);
    return true;
}

//==============================================================================
namespace
{
bool rewriteArchive (const juce::File& file, const Changes& changes, juce::String& error,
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
    std::vector<size_t> kept;
    std::map<size_t, juce::String> newNames;
    std::map<size_t, NewData> newData;
    std::map<juce::String, juce::MemoryBlock> newContent;     // by new name, to check the result
    for (size_t i = 0; i < entries.size(); ++i)
    {
        auto& name = entries[i].name;
        if (changes.remove.count (name) > 0)
            continue;
        kept.push_back (i);
        auto renamed = changes.rename.find (name);
        if (renamed != changes.rename.end())
            newNames.emplace (i, renamed->second);
        auto content = changes.content.find (name);
        if (content != changes.content.end())
        {
            newData.emplace (i, NewData (content->second));
            newContent[renamed != changes.rename.end() ? renamed->second : name] = content->second;
        }
    }
    if (kept.size() == entries.size() && newNames.empty() && newData.empty())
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
                + XpnEditor::describeSize ((juce::uint64) toCopy) + " next to it.";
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
            auto start = (juce::int64) entries[i].localHeaderOffset, end = (juce::int64) regionEnd[i];
            auto renamed = newNames.find (i);
            auto data = newData.find (i);
            if (renamed != newNames.end() || data != newData.end())
            {
                // A new local header; the rest is copied, or replaced by the new content
                juce::uint8 h[30];
                ok = end - start >= 30 && in.setPosition (start) && in.read (h, 30) == 30 && rd32 (h) == kSigLocal;
                if (! ok)
                    break;
                auto nameLen = (juce::int64) rd16 (h + 26);
                auto name = renamed != newNames.end() ? renamed->second : entries[i].name;
                writeName (h + 4, name);
                if (data != newData.end())
                {
                    writeNewData (h + 4, data->second);
                    wr16 (h + 28, 0);
                }
                out.write (h, 30);
                out.write (name.toRawUTF8(), name.getNumBytesAsUTF8());
                if (data != newData.end())
                {
                    ok = out.write (data->second.deflated.getData(), data->second.deflated.getSize());
                    if (! ok)
                        break;
                    advanced (end - start);
                    continue;
                }
                start += 30 + nameLen;
                advanced (30 + nameLen);
                if (start > end)
                {
                    ok = false;
                    break;
                }
            }
            if (! copyBytes (in, out, start, end - start, buffer, kBufferSize, advanced))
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
                 && in.read (record.getData(), e.centralLength) == e.centralLength;
            auto renamed = newNames.find (kept[k]);
            auto data = newData.find (kept[k]);
            auto offset = newOffset[kept[k]];
            auto isRenamed = renamed != newNames.end(), hasData = data != newData.end();
            if (ok && (isRenamed || hasData || ! patchLocalOffset (record, offset)))
                record = rebuildRecord (record, e, offset, isRenamed ? &renamed->second : nullptr, hasData ? &data->second : nullptr);
            ok = ok && out.write (record.getData(), record.getSize());
            keptNames.add (isRenamed ? renamed->second : e.name);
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
    else if (! verify (temp, keptNames, newContent))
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

}
