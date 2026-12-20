bool ExplosionSelector(const Row* row)
{
    return row->Live() && row->pick == "explosion" && row->type == HF_TYPE_U32 && localstats::ExplosionReferenceKey(row->key);
}

std::string ExplosionSelectionName(const Row* row, double value)
{
    if (!ExplosionSelector(row) || value < StockTypeLimit(Delivery::Splash) || value > UINT32_MAX ||
        std::trunc(value) != value) return {};
    const auto found = sourceNames.find({Delivery::Splash, (uint64_t)value});
    return found == sourceNames.end() ? std::string{} : found->second;
}

bool ResolveExplosionSelection(const Row* row, double number, const std::string& name, double* value)
{
    if (!ExplosionSelector(row) || name.empty())
    {
        if (!name.empty() || (ExplosionSelector(row) && !(number >= 0 &&
            number < StockTypeLimit(Delivery::Splash) && std::trunc(number) == number))) return false;
        *value = number;
        return true;
    }
    const auto source = Resolve({Delivery::Splash, name, 0});
    if (!source) return false;
    *value = (double)source;
    return true;
}

/* SDK full names need not belong to the author's qualified status namespace. Keep those picks session-only. */
std::string SessionExplosionIdentity(const Row* row, double value)
{
    if (!ExplosionSelector(row) || value < StockTypeLimit(Delivery::Splash) ||
        !ExplosionSelectionName(row, value).empty()) return {};
    const auto* option = g_catalog.Reference("explosion", value);
    return option ? option->target : std::string{};
}

bool ResolveStagedExplosion(const Row* row, const Pend& edit, double* value)
{
    if (edit.sessionExplosion.empty()) return ResolveExplosionSelection(row, edit.value, edit.explosion, value);
    if (SessionExplosionIdentity(row, edit.value) != edit.sessionExplosion) return false;
    *value = edit.value;
    return true;
}
