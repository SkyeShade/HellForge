static bool StrengthAddress(const Row* stock, const Row* candidate)
{
    return candidate && candidate->Live() && candidate->component == stock->component && candidate->ref == stock->ref &&
        candidate->offset == stock->offset + 4 && candidate->type == HF_TYPE_F32 && candidate->pick.empty();
}

static bool OwnedStrength(const Item& selector, const Item& candidate)
{
    return !candidate.provider && candidate.depth == selector.depth && candidate.prefix == selector.prefix &&
        StrengthAddress(selector.row, candidate.row) && candidate.row->object == selector.row->object &&
        candidate.row->category == selector.row->category && candidate.row->target == selector.row->target &&
        candidate.row->slots == selector.row->slots && candidate.row->slot == selector.row->slot;
}

static size_t PresentedStrength(const std::vector<Item>& items, size_t selector)
{
    size_t begin = selector, end = selector + 1, found = items.size();
    while (begin && !items[begin - 1].header) --begin;
    while (end < items.size() && !items[end].header) ++end;
    for (size_t i = begin; i < end; ++i)
        if (OwnedStrength(items[selector], items[i]))
        {
            if (found != items.size()) return items.size();
            found = i;
        }
    return found;
}

static Item JoinedStrengthItem(const Item& selector, const Row* row)
{
    Item item; item.row = row; item.depth = selector.depth; item.prefix = selector.prefix;
    item.faceLabel = selector.row->label + " strength";
    return item;
}

static void GroupOneJoinedSlot(const std::vector<Item>& items, const Object* page, size_t i,
    std::map<size_t, std::vector<Item>>& adjacent, std::set<size_t>& moved)
{
    const auto& selector = items[i];
    const auto* link = Address(selector.namedStatus);
    if (!link || selector.provider || !SameStatusSelector(selector.namedStatus, selector.row)) return;
    const size_t existing = PresentedStrength(items, i);
    if (existing < items.size()) moved.insert(existing);
    auto& group = adjacent[i];
    const auto& strength = ViewRows(link->target, page, link->payload).strength;
    if (CustomStatusView(&strength, true).has)
        group.push_back(JoinedStrengthItem(selector, &strength));
}

void GroupJoinedStatusRows(std::vector<Item>& items, const Object* page)
{
    std::map<size_t, std::vector<Item>> adjacent;
    std::set<size_t> moved;
    for (size_t i = 0; i < items.size(); ++i) GroupOneJoinedSlot(items, page, i, adjacent, moved);
    if (adjacent.empty()) return;
    std::vector<Item> arranged;
    arranged.reserve(items.size() + adjacent.size());
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (moved.count(i)) continue;
        arranged.push_back(std::move(items[i]));
        if (auto group = adjacent.find(i); group != adjacent.end())
            for (auto& row : group->second) arranged.push_back(std::move(row));
    }
    items = std::move(arranged);
}

static const Row* ReadyChooser(const Item& item, bool proposed = false)
{
    if (item.namedStatus) return SameStatusSelector(item.namedStatus, item.row, proposed) ? item.namedStatus : nullptr;
    const auto* link = Address(item.row);
    return CustomStatusEffectRow(item.row) && link && Read(*link) &&
        BindingLock(*link, proposed).empty() ? item.row : nullptr;
}

int StatusChooserIndex(const std::vector<Item>& items, const Row* row)
{
    if (!CustomStatusEffectRow(row)) return -1;
    const Row* target = CustomStatusEffectFor(row);
    int fallback = -1;
    bool ambiguous = false;
    for (int i = 0; i < (int)items.size(); ++i)
    {
        const Row* candidate = ReadyChooser(items[i]);
        if (!candidate || CustomStatusEffectFor(candidate) != target) continue;
        if (candidate == row) return i;
        if (fallback >= 0) ambiguous = true;
        fallback = i;
    }
    return ambiguous ? -1 : fallback;
}
