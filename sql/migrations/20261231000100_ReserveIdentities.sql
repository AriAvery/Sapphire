-- Enforce the same case-insensitive name comparison as the lobby. Do not
-- silently pick a winner if an older save already contains duplicate names.
ALTER TABLE accounts MODIFY account_id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT;
ALTER TABLE charainfo ADD UNIQUE INDEX character_name (Name), ADD UNIQUE INDEX character_entity (EntityId);

-- Keep both ID spaces above deleted characters. The offline range is also
-- bounded by the local FFXIV_CHR profile directories when creating a character.
CREATE TABLE IF NOT EXISTS charactersequence (
  Id TINYINT PRIMARY KEY,
  LastEntity INT UNSIGNED NOT NULL,
  LastCharacter BIGINT UNSIGNED NOT NULL,
  LastOffline BIGINT UNSIGNED NOT NULL
) ENGINE=InnoDB;
INSERT IGNORE INTO charactersequence
SELECT 1, GREATEST(COALESCE(MAX(EntityId), 0), 2097152),
       GREATEST(COALESCE(MAX(CASE WHEN CharacterId NOT BETWEEN 18294859873910785 AND 18294864168878079 THEN CharacterId END), 0), 18014398526259200),
       COALESCE(MAX(CASE WHEN CharacterId BETWEEN 18294859873910785 AND 18294864168878079 THEN CharacterId END), 18294859873910784)
FROM charainfo;
