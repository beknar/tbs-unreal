"""Which effect of the packs stands for what in the game."""
import unreal as u

EFFECTS = {"muzzle": "NS_MuzzleFlash_4X", "impact": "NS_Impact_Metal", "energy": "NS_Energy_Impact_1", "bolt_rod": "NS_Projectile_Rod_V1", "hit_rod": "NS_Hit_Rod_V1", "muzzle_rod": "NS_Muzzle_Orb01",
           "slash_wind": "NS_SlashImpact_Wind", "slash_neon": "NS_SlashImpact_Neon", "slash_fire": "NS_SlashImpact_Fire", "slash_shadow": "NS_SlashImpact_Shadow", "slash_lightning": "NS_SlashImpact_Lightning",
           "wave_blood": "NS_ShockWave_03", "wave_blue": "NS_ShockWave_02", "curse": "NS_Absorption_Purple", "raise": "NS_Absorption_Green", "rune": "NS_Aura_04", "sanctum": "NS_Aura_09", "pact": "NS_Aura_11",
           "heal": "NS_Aura_02", "regen": "NS_Aura_07", "friend": "NS_Aura_13", "plague": "NS_Absorption_Green", "frost": "NS_Aura_04", "doze": "NS_SmokePuff_01", "puff": "NS_SmokePuff_01", "spark": "NS_Muzzle_Orb01",
           "pillar": "NS_UpwardFire_01", "boom": "NS_Explosion_02", "boom_ground": "NS_GroundExplosion_01", "boom_big": "NS_BigExplosion_01",
           "vortex_void": "NS_Vortex_Void", "vortex_space": "NS_Vortex_Space"}
for look, name in {"fireball": "Fireball01", "ghostly": "Ghostly01", "icicle": "Icicle01", "arrow": "MagicArrow01", "orb1": "Orb01", "orb2": "Orb02", "lightning": "Lightning01", "sun": "Sun01", "star": "ShootingStar01",
                   "yinyang": "YinYang01", "poison": "PoisonDart01"}.items():
    EFFECTS |= {f"{key}_{look}": f"NS_{part}_{name}" for key, part in (("bolt", "Projectile"), ("hit", "Hit"), ("muzzle", "Muzzle"))}
EFFECTS |= {f"shield_{name.lower()}": f"NS_Shield_{name}_01" for name in ("Cosmic", "Fire", "Holy", "Ice", "Light", "Rock", "Shadow", "Water", "Wind")}


def systems(registry):
    """Every effect the game names, found by its asset's name in whichever pack has it."""
    wanted = set(EFFECTS.values())
    found = {str(a.asset_name): a for a in registry.get_assets_by_class(u.TopLevelAssetPath("/Script/Niagara", "NiagaraSystem"), True) if str(a.asset_name) in wanted}
    missing = wanted - set(found)
    if missing:
        raise RuntimeError(f"no effects called {sorted(missing)}")
    return {key: found[name] for key, name in EFFECTS.items()}
