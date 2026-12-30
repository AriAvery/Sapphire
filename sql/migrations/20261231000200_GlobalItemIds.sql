-- Every bag and estate slot references just itemId. Refuse ambiguous legacy
-- references instead of renumbering one owner's items behind their back.
ALTER TABLE charaglobalitem
  ADD UNIQUE INDEX global_item_id (itemId),
  MODIFY itemId INT NOT NULL AUTO_INCREMENT,
  AUTO_INCREMENT = 5242881;
