//////////////////////////////////////////////////////////////////////
// HudItem.h: класс предок для всех предметов имеющих
//			  собственный HUD (CWeapon, CMissile etc)
//////////////////////////////////////////////////////////////////////

#pragma once

class CSE_Abstract;
class CPhysicItem;
class NET_Packet;
struct HUD_SOUND;
class CInventoryItem;
struct attachable_hud_item;
class motion_marks;
class CMotionDef;

#include "actor_defs.h"

class CHUDState
{
public:
    enum EHudStates
    {
        eIdle,
        eFire,
        eFire2,
        eReload,
        eShowing,
        eHiding,
        eHidden,
        eMisfire,
        eMagEmpty,
        eSwitch,
        eSprintStart,
        eSprintEnd,
        eBore,
        eDeviceSwitch,
        eThrowStart,
        eReady,
        eThrow,
        eThrowEnd,
    };

private:
    u32 m_hud_item_state;
    u32 m_nextState;
    u32 m_dw_curr_state_time;

protected:
    u32 m_dw_curr_substate_time;

public:
    CHUDState() { SetState(eHidden); }
    IC u32 GetNextState() const { return m_nextState; }
    IC u32 GetState() const { return m_hud_item_state; }
    IC void SetState(u32 v)
    {
        m_hud_item_state = v;
        m_dw_curr_state_time = Device.dwTimeGlobal;
        ResetSubStateTime();
    }
    IC void SetNextState(u32 v) { m_nextState = v; }
    IC u32 CurrStateTime() const { return Device.dwTimeGlobal - m_dw_curr_state_time; }
    IC void ResetSubStateTime() { m_dw_curr_substate_time = Device.dwTimeGlobal; }
    virtual void SwitchState(u32 S) = 0;
    virtual void OnStateSwitch(u32 S, u32 oldState) = 0;
};

class CHudItem : public CHUDState
{
protected: //чтоб нельзя было вызвать на прямую
    CHudItem();
    virtual ~CHudItem() = default;
    virtual DLL_Pure* _construct();

    Flags16 m_huditem_flags;
    enum
    {
        fl_pending = (1 << 0),
        // = (1 << 1),
        fl_inertion_enable = (1 << 2),
        fl_inertion_allow = (1 << 3),
        fl_bobbing_allow = (1 << 4),
    };

    // Motion data
    const CMotionDef* m_current_motion_def;
    shared_str m_current_motion;
    u32 m_dwMotionCurrTm;
    u32 m_dwMotionStartTm;
    u32 m_dwMotionEndTm;
    u32 m_startedMotionState;

    bool m_bStopAtEndAnimIsRunning{};
    bool SprintType{};
    bool BobbingEnable{};
    u32 m_dwStateTime{};

public:
    virtual void Load(LPCSTR section);
    virtual CHudItem* cast_hud_item() { return this; }

    virtual void PlaySound(HUD_SOUND& snd, const Fvector& position, bool overlap = false);

    ///////////////////////////////////////////////
    // общие функции HUD
    ///////////////////////////////////////////////
    virtual void StopHUDSounds(){};

    //для предачи команд владельцем
    virtual bool Action(s32 cmd, u32 flags);

    virtual void OnDrawUI(){};

    virtual bool IsHidden() const { return GetState() == eHidden; } // Does weapon is in hidden state
    virtual bool IsHiding() const { return GetState() == eHiding; }
    virtual bool IsShowing() const { return GetState() == eShowing; }
    //посылка сообщения на сервер о смене состояния оружия
    virtual void SwitchState(u32 S);
    //прием сообщения с сервера и его обработка
    virtual void OnStateSwitch(u32 S, u32 oldState);
    virtual void OnEvent(NET_Packet& P, u16 type);

    virtual void OnH_A_Chield();
    virtual void OnH_B_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnH_A_Independent();

    virtual BOOL net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();

    virtual bool Activate(bool = false);
    virtual void Deactivate(bool = false);

    virtual void OnActiveItem(){};
    virtual void OnHiddenItem(){};

    virtual void OnAnimationEnd(u32 state);
    virtual void OnMotionMark(u32 state, const motion_marks&){};
    virtual void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd);

    virtual void PlayAnimIdle();
    bool TryPlayAnimIdle();
    virtual bool IsZoomed() const { return false; }
    float op22_ZoomFactor() const { return m_fZoomRotationFactor; } // OP22: 0..1 - насколько худ в прицеливании
    float op22_NextZoomRotationFactor() const; // OP22 (02.12 scope3d v2) Camera update precedes the HUD update.
    float op22_ZoomRotationStep() const; // OP22 (05.12 ads): шаг фактора входа в прицел за кадр (op22_ads_smooth/time)
    // virtual void	PlayAnimBore		();
    virtual void PlayAnimIdleMoving();
    virtual void PlayAnimIdleMovingSlow();
    virtual void PlayAnimIdleSprint();
    virtual void PlayAnimSprintStart();
    virtual void PlayAnimSprintEnd();
    virtual void PlayAnimIdleMovingCrouch();
    virtual void PlayAnimIdleMovingCrouchSlow();
    virtual void PlayAnimDeviceSwitch(){};

    virtual bool NeedBlendAnm();

    virtual void UpdateCL();
    virtual void renderable_Render(u32 context_id, IRenderable* root);

    virtual void Hide(bool = false) {}
    virtual void Show(bool = false) {}

    virtual void UpdateXForm() = 0;

    u32 PlayHUDMotion(std::initializer_list<const char*>, const bool bMixIn, const u32 state, const bool randomAnim = true, float speed = 1.f);
    u32 PlayHUDMotion(const char* M, const bool bMixIn, const u32 state, const bool randomAnim = true, float speed = 1.f);
    u32 PlayHUDMotion_noCB(const shared_str& M, const bool bMixIn, const bool randomAnim = true, float speed = 1.f);

    bool AnimationExist(const char* M) const;
    void StopCurrentAnimWithoutCallback();

    attachable_hud_item* HudItemData() const;
    bool used_cop_fire_point() const;
    virtual void on_a_hud_attach();
    virtual void on_b_hud_detach();
    const shared_str& HudSection() const { return hud_sect; }
    // OP22: вид ствола по надетому прицелу меняет hud-секцию без смены секции предмета - параметры hud перечитываются
    void op22_LoadHudBase();
    virtual void op22_ReloadHud() { op22_LoadHudBase(); }

    BOOL GetHUDmode();
    IC void SetPending(BOOL H) { m_huditem_flags.set(fl_pending, H); }
    IC BOOL IsPending() const { return !!m_huditem_flags.test(fl_pending); }

    void PlayBlendAnm(LPCSTR name, float speed = 1.f, float power = 1.f, bool stop_old = true);

    virtual void render_hud_mode(u32 context_id, IRenderable* root){};
    virtual bool need_renderable() { return true; };
    virtual void render_item_3d_ui() {}
    virtual bool render_item_3d_ui_query() { return false; }
    virtual bool CheckCompatibility(CHudItem*) { return true; }

protected:
    BOOL hud_mode;
    shared_str hud_sect;

    //кадры момента пересчета XFORM и FirePos
    u32 dwFP_Frame;
    u32 dwXF_Frame;

protected:
    u32 m_animation_slot;

public:
    IC u32 animation_slot() { return m_animation_slot; }

private:
    CPhysicItem* m_object;
    CInventoryItem* m_item;
    // OP22 (28.11 perf): вес для пружины поз хранится на экземпляре предмета.
    mutable u32 m_op22_hud_weight_frame{u32(-1)};
    mutable float m_op22_hud_weight{1.f};

public:
    IC CPhysicItem& object() const
    {
        VERIFY(m_object);
        return (*m_object);
    }
    IC CInventoryItem& item() const
    {
        VERIFY(m_item);
        return (*m_item);
    }
    float op22_HudPoseWeight() const; // OP22 (28.11 perf): общий вес для рук и модели предмета.

    virtual void on_renderable_Render(u32 context_id, IRenderable* root) = 0;

public:
    class CWeaponBobbing
    {
    public:
        CWeaponBobbing() = delete;
        CWeaponBobbing(CHudItem* parent);
        ~CWeaponBobbing() = default;

        void Update(Fmatrix& m, Fmatrix& m2);
        void CheckState();

    private:
        CHudItem* parent_hud_item;
        float fTime;
        Fvector vAngleAmplitude;
        float fYAmplitude;
        float fSpeed;

        u32 dwMState;
        float fReminderFactor;
        bool is_limping;
        bool m_bZoomMode;

        float m_fAmplitudeController;
        float m_fAmplitudeRun;
        float m_fAmplitudeWalk;
        float m_fAmplitudeLimp;

        float m_fSpeedRun;
        float m_fSpeedWalk;
        float m_fSpeedLimp;

        float m_fCrouchFactor;
        float m_fZoomFactor;
        float m_fScopeZoomFactor;
    };
    std::unique_ptr<CWeaponBobbing> m_bobbing;

    virtual u8 GetCurrentHudOffsetIdx() const { return 0; }
    virtual float GetHudFov(); // Получить HUD FOV от текущего оружия игрока
    void UpdateHudAdditional(Fmatrix&, const bool need_update_collision = false);
    void op22_HudRecoilKick(float strength); // OP22: процедурная отдача модели оружия (op22_wpn_recoil)
    void op22_OnHudAnim(const char* anm); // OP22 (27.11): начало анимации худа - манера действия (op22_hud_variety)
    void op22_HudStep(int leg, float power); // OP22 (27.11): шаг актора - толчок рук на опорную ногу (op22_hud_steps)
    void op22_HudHitKick(const Fvector& dir, float power); // OP22 (27.11): попадание по актору (op22_hud_hit)
    bool HudBobbingAllowed() const { return m_huditem_flags.test(fl_bobbing_allow); }
    bool AnmIdleMovingAllowed() const;
    void AllowHudBobbing(BOOL B) { m_huditem_flags.set(fl_bobbing_allow, B); }
    void GetBoneOffsetPosDir(const shared_str& bone_name, Fvector& dest_pos, Fvector& dest_dir, const Fvector& offset);
    //Функция из ганслингера для приблизительной коррекции разности фовов худа и мира. Так себе на самом деле, но более годных способов я не нашел.
    void CorrectDirFromWorldToHud(Fvector& dir);
    float GetLastHudFov() const { return m_nearwall_last_hud_fov; }

protected:
    float UpdateHudFov(bool force_hip_fov); // OP22 (02.12 scope3d v2) Reuse the usual near-wall calculation.
    enum CollisionWeaponType : size_t
    {
        CWeaponBase,
        Pistol,
        SniperRifle,
        RPG,
        RG_6,
        Groza,
        FN2000,
        BM_16,
        Bolt,
        Detector,
        Knife_and_other,
        Binocular,
        _CollisionWeaponTypesCount_
    };
    virtual size_t GetWeaponTypeForCollision() const { return Knife_and_other; }
    virtual Fvector GetPositionForCollision() { return Device.vCameraPosition; }
    virtual Fvector GetDirectionForCollision() { return Device.vCameraDirection; }
    float m_fZoomRotationFactor{}; //от 0 до 1, показывает насколько процентов мы перемещаем HUD
    float m_fZoomRotateTime{}; //время приближения
    bool is_second_zoom_offset_enabled{}; // OP22: alt sight of NLC weapons (use_alt_aim_hud)
    bool AimAlt{};
    u32 skip_updated_frame{};
    bool HudInertionAllowed() const { return m_huditem_flags.test(fl_inertion_allow); }
    void AllowHudInertion(BOOL B) { m_huditem_flags.set(fl_inertion_allow, B); }
    void TimeLockAnimation();
    virtual void DeviceUpdate(){};

private:
    shared_str world_sect;
    float hud_recalc_koef{};
    void UpdateCollision(Fmatrix& trans);
    bool CollisionAllowed() const;
    bool m_nearwall_on{};
    float m_nearwall_target_hud_fov{}, m_nearwall_target_aim_hud_fov{};
    float m_nearwall_dist_max{}, m_nearwall_dist_min{};
    float m_nearwall_last_hud_fov{};
    float m_nearwall_speed_mod{}, m_nearwall_hud_offset_speed{};
    Fvector m_nearwall_target_hud_offset{}, m_nearwall_target_hud_rotate{};
    float saved_rq_range{};
    Fvector m_nearwall_last_pos{}, m_nearwall_last_rot{};

    Fvector m_strafe_offset[3][2]{}, m_lookout_offset[3][2]{}, m_jump_offset[3][2]{}, m_fall_offset[2][2]{}, m_landing_offset[2][2]{}, m_move_offset[3]{}, m_walk_offset[3]{};
    Fvector current_difference[2]{}, current_strafe[2]{}, current_lookout[2]{}, current_jump[2]{}, current_move[2]{}, current_walk[2]{};

    // OP22: процедурная отдача и «дыхание» модели оружия (op22_wpn_recoil, op22_wpn_breath; HudItem.cpp)
    Fvector m_op22_rec_pos{}, m_op22_rec_pos_v{}, m_op22_rec_rot{}, m_op22_rec_rot_v{};
    float m_op22_breath_t{};
    // OP22 (27.11): дыхание циклом, дрейф и тремор шумом, состояние тела, манера действия (op22_UpdateProcedural)
    float m_op22_breath_phase{}, m_op22_breath_period{4.f}, m_op22_excite{};
    Fvector m_op22_var_pos{}, m_op22_var_pos_v{}, m_op22_var_rot{}, m_op22_var_rot_v{}, m_op22_var_tpos{}, m_op22_var_trot{};
    float m_op22_burst{}, m_op22_sag{}, m_op22_prev_zoom{}; // очередь (усталость плеча), прицеливание по дуге
    u8 m_op22_ads_idx{}; // OP22 (05.12 ads): последняя поза прицеливания - для плавного выхода к бедру
    // OP22 (03.12 scope3d v4 axial entry) Use the same alignment curve for the ADS arc and pivot.
    void op22_UpdateProcedural(Fvector& offs, Fvector& rot, bool aiming, u32 moving_state, float ads_pose, bool axial_entry);

    // OP22 (27.11, 3.251): походка от шагов вместо синусоиды (op22_hud_gait)
    float m_op22_gait_phase{}, m_op22_gait_period{0.55f}, m_op22_gait_side{1.f}, m_op22_gait_amp{1.f}, m_op22_gait_last{-1.f};
    float m_op22_gait_on{}, m_op22_gait_on_v{};
    u32 m_op22_gait_n{};
    Fvector m_op22_gait_out[2]{}, m_op22_gait_out_v[2]{}; // смещение и поворот походки после сглаживания
    void op22_GaitBob(Fmatrix& m, Fmatrix& m2, u32 mstate, float amp);
    // мягкие переходы поз (op22_hud_soft): стрейф, наклон, прыжок, присед, ходьба, стена
    Fvector m_op22_soft_v[6][2]{};
    void op22_Ease(Fvector& cur, Fvector& vel, const Fvector& tgt, float T, float zeta);
    // крен при повороте мышью и усилие руки (op22_hud_bank)
    Fvector m_op22_prev_dir{};
    float m_op22_turn{}, m_op22_bank{}, m_op22_bank_v{}, m_op22_effort{};
    // моторика: прерывистые поправки руки вместо плавного блуждания (op22_hud_motor)
    float m_op22_mc_c[4]{}, m_op22_mc_c0[4]{}, m_op22_mc_c1[4]{}, m_op22_mc_t{}, m_op22_mc_dur{}, m_op22_mc_next{0.3f};
    // тело: усталость руки в прицеле, задержка дыхания при вскидке (op22_body_state)
    float m_op22_ads_hold{}, m_op22_breath_hold_t{}, m_op22_breath_mul{1.f};
    bool m_op22_full_prev{};
    // точка опоры поворотов (op22_hud_pivot): плечо/кисть от бедра и в прицеле, оси худа
    Fvector m_op22_pivot[2]{};
    // трасса (op22_hud_trace): события кадра и имя начатой анимации
    u32 m_op22_ev{};
    string64 m_op22_ev_anm{};
    void op22_TraceWrite(const Fmatrix& trans, const Fvector& offs, const Fvector& rot, u32 mstate);

    float m_base_fov{};

    bool allow_bobbing{true};

    struct inertion_params
    {
        float m_pitch_offset_r;
        float m_pitch_offset_n;
        float m_pitch_offset_d;
        float m_pitch_low_limit;
        // отклонение модели от "курса" из за инерции во время движения
        float m_origin_offset;
        // отклонение модели от "курса" из за инерции во время движения с прицеливанием
        float m_origin_offset_aim;
        // скорость возврата худ модели в нужное положение
        float m_tendto_speed;
        // скорость возврата худ модели в нужное положение во время прицеливания
        float m_tendto_speed_aim;
    } inertion_data{}; //--#SM+#--
    Fvector inert_st_last_dir{};
    Fvector op22_inert_vel{}; // OP22: скорость инерции 2-го порядка (op22_hud_inertion_spring)
    void UpdateInertion(Fmatrix& trans);
    float GetInertionFactor() const { return 1.f; } //--#SM+#--
    float GetInertionPowerFactor() const { return 0.5f; } //--#SM+#--
    bool HudInertionEnabled() const { return m_huditem_flags.test(fl_inertion_enable); }
    void EnableHudInertion(BOOL B) { m_huditem_flags.set(fl_inertion_enable, B); }
};