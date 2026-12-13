/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license: https://github.com/azerothcore/azerothcore-wotlk/blob/master/LICENSE-AGPL3
 */

#include "list"
#include "string"
#include "random"

#include "ScriptMgr.h"
#include "Player.h"
#include "Config.h"
#include "Chat.h"
#include "Configuration/Config.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Mail.h"
#include "ObjectMgr.h"

// Optional: mod-random-enchants-enhanced. Its header defines
// RANDOM_ENCHANTS_ENHANCED_LEVELUP_REWARD when it offers RollLevelUpReward;
// with an older copy, or without the module, rewards simply do not roll.
#if __has_include("random_enchants_enhanced.h")
#include "random_enchants_enhanced.h"
#endif

// Optional: mod-playerbots, to tell random bots apart.
#if defined(MOD_PLAYERBOTS) && __has_include("RandomPlayerbotMgr.h")
#include "RandomPlayerbotMgr.h"
#define LEVELUP_HAS_PLAYERBOTS 1
#endif

using namespace std;
using namespace Acore::ChatCommands;

namespace
{
    char const* const NO_SPACE_MESSAGE = "You don't have any space in your bags.";

    // Read at config load (startup and .reload config), not per level-up: a
    // per-call read logs a warning each time when the installed conf lacks the keys.
    struct LevelUpMailConfig
    {
        bool mailWhenBagsFull = true;
        std::string subject = "Level-up reward";
        std::string body = "Your bags were full, so your level-up reward was mailed to you.";
    };

    LevelUpMailConfig s_mailConfig;

    bool IsRandomBot(Player* player)
    {
#ifdef LEVELUP_HAS_PLAYERBOTS
        return sRandomPlayerbotMgr.IsRandomBot(player);
#else
        (void)player;
        return false;
#endif
    }

    void RollReward(Player* player, Item* item, bool announce)
    {
#ifdef RANDOM_ENCHANTS_ENHANCED_LEVELUP_REWARD
        RandomEnchantsEnhanced::RollLevelUpReward(player, item, announce);
#else
        (void)player;
        (void)item;
        (void)announce;
#endif
    }

    std::string GetItemName(Player* player, ItemTemplate const* proto)
    {
        std::string name = proto->Name1;
        if (ItemLocale const* il = sObjectMgr->GetItemLocale(proto->ItemId))
            ObjectMgr::GetLocaleString(il->Name, player->GetSession()->GetSessionDbLocaleIndex(), name);
        return name;
    }

    // Picks a random item_template entry and its stack size.
    bool PickRewardItem(uint32& itemId, uint32& count)
    {
        QueryResult result = WorldDatabase.Query("SELECT entry FROM item_template");
        if (!result)
            return false;

        list<int> itemlist;
        do
        {
            int entry = result->Fetch()[0].Get<uint32>();
            itemlist.emplace_back(entry);
        } while (result->NextRow());

        if (itemlist.empty())
            return false;

        int size = itemlist.size();
        random_device rd;
        mt19937 gen(rd());
        uniform_int_distribution<> distr(0, size - 1);
        auto itemlistFront = itemlist.begin();
        advance(itemlistFront, distr(gen));
        int item = *itemlistFront;

        QueryResult stackResult = WorldDatabase.Query("SELECT stackable FROM item_template as t WHERE t.entry = " +
                                                      to_string(item));
        if (!stackResult)
            return false;

        itemId = item;
        count = stackResult->Fetch()[0].Get<uint32>();
        return true;
    }

    // Mails `count` of the reward to the player. Returns whether it was mailed.
    bool MailReward(Player* player, ItemTemplate const* proto, uint32 count)
    {
        Item* item = Item::CreateItem(proto->ItemId, count, player);
        if (!item)
            return false;

        RollReward(player, item, false);

        // CreateItem puts an item that gets a random suffix on the player's item
        // save queue. A mailed item must not stay there: the next inventory save
        // would find nothing at its bag position and flag it as removed. This has
        // to happen before SaveToDB, which resets the item's queue position
        // without unqueuing it.
        item->RemoveFromUpdateQueueOf(player);

        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        item->SaveToDB(trans);
        MailDraft(s_mailConfig.subject, s_mailConfig.body)
            .AddItem(item)
            .SendMailTo(trans, MailReceiver(player), MailSender(player, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
        CharacterDatabase.CommitTransaction(trans);

        std::string what = GetItemName(player, proto);
        if (count > 1)
            what += " x" + std::to_string(count);

        ChatHandler(player->GetSession()).PSendSysMessage("Your bags are full: your level-up reward, {}, was mailed to you.", what);
        return true;
    }

    // Gives the reward: what fits goes into the bags, and the part that did not
    // fit for lack of space is mailed. Used by the level hook and by .lu itemsel.
    void GiveReward(Player* player, uint32 itemId, uint32 count)
    {
        ChatHandler chat(player->GetSession());

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto)
        {
            chat.PSendSysMessage(NO_SPACE_MESSAGE);
            return;
        }

        count = std::min(count, proto->GetMaxStackSize());
        if (count == 0)
        {
            chat.PSendSysMessage(NO_SPACE_MESSAGE);
            return;
        }

        // Limit first. The core reports a count the player may not carry (unique
        // or limited items) as "no space" too, and that part is never mailed.
        uint32 overLimit = 0;
        if (player->CanTakeMoreSimilarItems(itemId, count, nullptr, &overLimit) != EQUIP_ERR_OK)
            count -= std::min(overLimit, count);

        if (count == 0)
        {
            chat.PSendSysMessage(NO_SPACE_MESSAGE);
            return;
        }

        ItemPosCountVec dest;
        uint32 noSpace = 0;
        InventoryResult msg = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count, &noSpace);

        uint32 toBags = (msg == EQUIP_ERR_OK) ? count : (dest.empty() ? 0 : count - std::min(noSpace, count));
        uint32 toMail = (msg == EQUIP_ERR_INVENTORY_FULL) ? count - toBags : 0;

        bool stored = false;
        if (toBags > 0 && !dest.empty())
        {
            if (Item* item = player->StoreNewItem(dest, itemId, true))
            {
                player->SendNewItem(item, toBags, true, false);
                RollReward(player, item, true);
                stored = true;
            }
        }

        bool mailed = false;
        if (toMail > 0 && s_mailConfig.mailWhenBagsFull && !IsRandomBot(player))
            mailed = MailReward(player, proto, toMail);

        if (!stored && !mailed)
            chat.PSendSysMessage(NO_SPACE_MESSAGE);
    }
}

// Add player scripts
class levelup : public PlayerScript
{
public:
    levelup() : PlayerScript("levelup") {}

    void OnPlayerLogin(Player* /*player*/) override
    {

    }
    void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override {

        if (sConfigMgr->GetOption<bool>("levelup.Enable", true)) {

            uint32 itemId = 0;
            uint32 count = 0;
            if (PickRewardItem(itemId, count))
                GiveReward(player, itemId, count);
        }
    }
};

class levelupWorld : public WorldScript
{
public:
    levelupWorld() : WorldScript("levelupWorld", {
        WORLDHOOK_ON_AFTER_CONFIG_LOAD
    }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        LevelUpMailConfig cfg;
        cfg.mailWhenBagsFull = sConfigMgr->GetOption<bool>("levelup.MailWhenBagsFull", true);
        cfg.subject = sConfigMgr->GetOption<std::string>("levelup.MailSubject", "Level-up reward");
        cfg.body = sConfigMgr->GetOption<std::string>("levelup.MailBody", "Your bags were full, so your level-up reward was mailed to you.");
        s_mailConfig = cfg;
    }
};

class levelupCommand : public CommandScript
{
public:
    levelupCommand(): CommandScript("levelupCommand") {}

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable levelupCommandTable =
                {
                        {"itemsel", HandlelevelupItemSelCommand, SEC_ADMINISTRATOR, Console::Yes},
                };
        static ChatCommandTable levelupCommandBaseTable =
                {
                        {"lu", levelupCommandTable},
                };
        return levelupCommandBaseTable;
    }

    static bool HandlelevelupItemSelCommand(ChatHandler *handler)
    {
        if (!handler->GetSession())
        {
            handler->SendSysMessage("This command must be used by a character in game.");
            handler->SetSentErrorMessage(true);
            return false;
        }

        Player *player = handler->GetSession()->GetPlayer();

        if(!player)
            return false;

        if (player->IsInCombat())
        {
            handler->SendSysMessage("You can't use this command while in combat!");
            handler->SetSentErrorMessage(true);
            return false;
        }

        uint32 itemId = 0;
        uint32 count = 0;
        if (!PickRewardItem(itemId, count))
        {
            handler->SendSysMessage("No reward item could be picked.");
            handler->SetSentErrorMessage(true);
            return false;
        }

        handler->SendSysMessage(std::to_string(itemId));
        GiveReward(player, itemId, count);

        return true;
    }
};


// Add all scripts in one
void AddlevelupScripts()
{
    new levelup();
    new levelupWorld();
    new levelupCommand();
}
